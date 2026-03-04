#include <data.h>
#include "lifegrd.h"
#include "canfestival.h"
#include "dcf.h"
#include "sysdep.h"

void ConsumerHeartbeatAlarm(CO_Data *d, UNS32 id);
void ProducerHeartbeatAlarm(CO_Data *d, UNS32 id);
UNS32 OnHearbeatProducerUpdate(CO_Data *d, const indextable *unused_indextable, UNS8 unused_bSubindex);

void GuardTimeAlarm(CO_Data *d, UNS32 id);
UNS32 OnNodeGuardUpdate(CO_Data *d, const indextable *unused_indextable, UNS8 unused_bSubindex);

/* 获取该节点的运行状态 */
e_nodeState getNodeState(CO_Data *d, UNS8 nodeId)
{
  e_nodeState networkNodeState = Unknown_state;
#if NMT_MAX_NODE_ID > 0
  if(nodeId < NMT_MAX_NODE_ID)
		networkNodeState = d->NMTable[nodeId];
#endif
  return networkNodeState;
}

/* 主站对从站的心跳包倒计时回调函数 */
void ConsumerHeartbeatAlarm(CO_Data *d, UNS32 id)
{
	/* 心跳包入口中，元素的16-24位存储节点ID */
  UNS8 nodeId = (UNS8)(((d->ConsumerHeartbeatEntries[id]) & (UNS32)0x00FF0000) >> (UNS8)16);

	/* 将该定时器清空 */
  d->ConsumerHeartBeatTimers[id] = TIMER_NONE;
  
	/* 将该节点状态置为掉线 */
  d->NMTable[nodeId] = Disconnected;

	/* 调用钩子函数 */
  (*d->heartbeatError)(d, nodeId);
}

/* 处理心跳/节点保护报文 */
void proceedNODE_GUARD(CO_Data* d, Message* m )
{
	/* 取出节点ID */
  UNS8 nodeId = (UNS8)GET_NODE_ID((*m));

	/* 远程帧，主站发给从站的请求状态报文 */
  if(m->rtr == 1)
	{
		/* 比对一下节点ID是否吻合，如果吻合将自己的状态上报给主站 */
		if(nodeId == *d->bDeviceNodeId)
		{
			Message msg;
			UNS16 tmp = *d->bDeviceNodeId + 0x700;
			msg.cob_id = UNS16_LE(tmp);
			msg.len = (UNS8)0x01;
			msg.rtr = 0;
			msg.data[0] = d->nodeState;
			if(d->toggle)
			{
				msg.data[0] |= 0x80 ;
				d->toggle = 0 ;
			}
			else
				d->toggle = 1 ;
			MSG_WAR(0x3130, "Sending NMT Nodeguard to master, state: ", d->nodeState);
			canSend(d->canHandle,&msg);
		}
  }
	/* 数据帧，从站发给主站的状态报文 */
	else
	{
		/* 取出状态值 */
		e_nodeState newNodeState = (e_nodeState)((*m).data[0] & 0x7F);

		MSG_WAR(0x3110, "Received NMT nodeId : ", nodeId);

		/* 将节点寿命值恢复满 */
		d->nodeGuardStatus[nodeId] = *d->LifeTimeFactor;

		/* 如果状态改变的话，变更状态并调用钩子函数 */
		if(d->NMTable[nodeId] != newNodeState)
		{
			(*d->post_SlaveStateChange)(d, nodeId, newNodeState);
			d->NMTable[nodeId] = newNodeState;
		}

		/* 如果从站刚启动，身为主站要给命令从站切换到运行状态 */
		if(d->NMTable[nodeId] == Initialisation)
		{
			MSG_WAR(0x3100, "The NMT is a bootup from node : ", nodeId);
			(*d->post_SlaveBootup)(d, nodeId);
		}

		/* 如果该节点上报过来的不是未知状态，则要对该节点进行重新倒计时 */
		if(d->NMTable[nodeId] != Unknown_state) 
		{
			UNS8 index, ConsumerHeartBeat_nodeId;
			for(index = (UNS8)0x00; index < *d->ConsumerHeartbeatCount; index++)
			{
				ConsumerHeartBeat_nodeId = (UNS8)(((d->ConsumerHeartbeatEntries[index]) & (UNS32)0x00FF0000) >> (UNS8)16);
				if (nodeId == ConsumerHeartBeat_nodeId)
				{
					TIMEVAL time = ( (d->ConsumerHeartbeatEntries[index]) & (UNS32)0x0000FFFF ) ;
					DelAlarm(d->ConsumerHeartBeatTimers[index]);
					d->ConsumerHeartBeatTimers[index] = SetAlarm(d, index, &ConsumerHeartbeatAlarm, MS_TO_TIMEVAL(time), 0);
				}
			}
		}
	}
}

/* 从站发送心跳包定时事件回调函数 */
void ProducerHeartbeatAlarm(CO_Data* d, UNS32 id)
{
	/* 发送心跳报文 */
  if(*d->ProducerHeartBeatTime)
	{
		Message msg;
		UNS16 tmp = *d->bDeviceNodeId + 0x700;
		msg.cob_id = UNS16_LE(tmp);
		msg.len = (UNS8)0x01;
		msg.rtr = 0;
		msg.data[0] = d->nodeState;

		MSG_WAR(0x3130, "Producing heartbeat: ", d->nodeState);
		canSend(d->canHandle,&msg);
  }
	else
	{
		d->ProducerHeartBeatTimer = DelAlarm(d->ProducerHeartBeatTimer);
	}
}

/* 节点保护定时事件回调函数 */
void GuardTimeAlarm(CO_Data* d, UNS32 id)
{
  if(*d->GuardTime) 
	{
    UNS8 i;

    MSG_WAR(0x00, "Producing nodeguard-requests: ", 0);

		/* 所有节点发一遍，并且将寿命值减一，那些寿命用完的要调用钩子函数 */
    for(i = 0; i < NMT_MAX_NODE_ID; i++) 
		{
      if(d->NMTable[i] != Unknown_state && i != *d->bDeviceNodeId) 
			{
        if(d->nodeGuardStatus[i] <= 0) 
				{
          MSG_WAR(0x00, "Node Guard alarm for nodeId : ", i);

          if(*d->nodeguardError) 
					{
            (*d->nodeguardError)(d, i);
          }

          d->NMTable[i] = Disconnected;
        }

        d->nodeGuardStatus[i]--;

        masterSendNMTnodeguard(d, i);
			}
		}
  } 
	else
	{
    d->GuardTimeTimer = DelAlarm(d->GuardTimeTimer);
  }
}

/* 0x100C、0x100D改变之后，可调用该回调函数，对节点保护报文进行重启 */
UNS32 OnNodeGuardUpdate(CO_Data *d, const indextable *unused_indextable, UNS8 unused_bSubindex)
{
  nodeguardStop(d);
  nodeguardInit(d);
  return 0;
}

/* 0x1017改变之后，可调用该回调函数，对心跳报文进行重启 */
UNS32 OnHeartbeatProducerUpdate(CO_Data *d, const indextable *unused_indextable, UNS8 unused_bSubindex)
{
  heartbeatStop(d);
  heartbeatInit(d);
  return 0;
}

/* 初始化心跳报文 */
void heartbeatInit(CO_Data *d)
{
  UNS8 index;
	
	/* 为0x1017注册回调函数，一旦改变用户就可调用该回调函数，对其心跳报文进行重启 */
  RegisterSetODentryCallBack(d, 0x1017, 0x00, &OnHeartbeatProducerUpdate);

  d->toggle = 0;

	/* 主站为所有从节点设置一个心跳报文触发时间 */
  for(index = (UNS8)0x00; index < *d->ConsumerHeartbeatCount; index++)
	{
		TIMEVAL time = (UNS16)((d->ConsumerHeartbeatEntries[index]) & (UNS32)0x0000FFFF);
		if(time)
		{
			d->ConsumerHeartBeatTimers[index] = SetAlarm(d, index, &ConsumerHeartbeatAlarm, MS_TO_TIMEVAL(time), 0);
		}
	}

	/* 从站设置一个心跳报文定时事件，不停地向主站发送心跳报文 */
  if(*d->ProducerHeartBeatTime)
  {
		TIMEVAL time = *d->ProducerHeartBeatTime;
		d->ProducerHeartBeatTimer = SetAlarm(d, 0, &ProducerHeartbeatAlarm, MS_TO_TIMEVAL(time), MS_TO_TIMEVAL(time));
  }
}

/* 初始化节点保护报文 */
void nodeguardInit(CO_Data* d)
{
	/* 为0x100C、0x100D注册回调函数，一旦改变用户就可调用该回调函数，对其节点保护报文进行重启 */
  RegisterSetODentryCallBack(d, 0x100C, 0x00, &OnNodeGuardUpdate);
  RegisterSetODentryCallBack(d, 0x100D, 0x00, &OnNodeGuardUpdate);

	/* 检查一下节点保护报文在字典中配置了没 */
	/* 如果配置了，就要开一个定时事件，并把所有节点寿命置为满状态 */
  if(*d->GuardTime && *d->LifeTimeFactor) 
	{
    UNS8 i;

    TIMEVAL time = *d->GuardTime;
    d->GuardTimeTimer = SetAlarm(d, 0, &GuardTimeAlarm, MS_TO_TIMEVAL(time), MS_TO_TIMEVAL(time));
    MSG_WAR(0x0, "GuardTime: ", time);

    for(i = 0; i < NMT_MAX_NODE_ID; i++) 
		{
      if(d->NMTable[i] != Unknown_state && i != *d->bDeviceNodeId) 
			{ 
        d->nodeGuardStatus[i] = *d->LifeTimeFactor;
      }
    }

    MSG_WAR(0x0, "Timer for node-guarding startet", 0);
  }
}

/* 心跳报文停止 */
void heartbeatStop(CO_Data *d)
{
  UNS8 index;
  for(index = (UNS8)0x00; index < *d->ConsumerHeartbeatCount; index++)
	{
		d->ConsumerHeartBeatTimers[index] = DelAlarm(d->ConsumerHeartBeatTimers[index]);
	}

  d->ProducerHeartBeatTimer = DelAlarm(d->ProducerHeartBeatTimer);
}

/* 节点保护报文停止 */
void nodeguardStop(CO_Data *d)
{
  d->GuardTimeTimer = DelAlarm(d->GuardTimeTimer);
}

/* 初始化心跳/节点保护报文 */
void lifeGuardInit(CO_Data *d)
{
	/* 初始化心跳报文 */
  heartbeatInit(d);
	/* 初始化节点保护报文 */
  nodeguardInit(d);
}

/* 停止心跳/节点保护报文 */
void lifeGuardStop(CO_Data *d)
{
	/* 停止心跳报文 */
  heartbeatStop(d);
	/* 停止节点保护报文 */
  nodeguardStop(d);
}

void _heartbeatError(CO_Data *d, UNS8 heartbeatID){}
void _post_SlaveBootup(CO_Data *d, UNS8 SlaveID)
{
	/* 主站要命令从站切换到运行状态 */
	if(*d->iam_a_slave == 0)
	{
		masterSendNMTstateChange(d, SlaveID, NMT_Start_Node);
		d->NMTable[SlaveID] = Operational;
	}
}
void _post_SlaveStateChange(CO_Data *d, UNS8 nodeId, e_nodeState newNodeState){}
void _nodeguardError(CO_Data *d, UNS8 id){}

