#include "nmtSlave.h"
#include "states.h"
#include "canfestival.h"
#include "sysdep.h"

/* 处理主站控制从站状态改变报文 */
void proceedNMTstateChange(CO_Data *d, Message *m)
{
	/* 从站在预运行状态、运行状态、停止状态下，才能接受改变 */
	if(d->nodeState == Pre_operational || d->nodeState == Operational || d->nodeState == Stopped) 
	{
		MSG_WAR(0x3400, "NMT received. for node :  ", (*m).data[1]);

		/* 只接受群发或者发给自己的报文 */
		if(((*m).data[1] == 0) || ((*m).data[1] == *d->bDeviceNodeId))
		{
			/* 判断一下改变的状态 */
			switch((*m).data[0])
			{
				/* 切换到运行状态 */
				case NMT_Start_Node:
					/* 只有预运行状态或者停止状态才允许切换到运行状态 */
					if((d->nodeState == Pre_operational) || (d->nodeState == Stopped))
					{
						setState(d, Operational);
					}
					break;

				/* 切换到停止状态 */
				case NMT_Stop_Node:
					/* 只有预运行状态或者运行状态才允许切换到停止状态 */
					if(d->nodeState == Pre_operational || d->nodeState == Operational)
					{
						setState(d, Stopped);
					}
					break;

				/* 切换到预运行状态 */
				case NMT_Enter_PreOperational:
					/* 只有运行状态或者停止状态才允许切换到停止状态 */
					if(d->nodeState == Operational || d->nodeState == Stopped)
					{
						setState(d, Pre_operational);
					}
					break;

				/* 切换到初始化状态 */
				case NMT_Reset_Node:
					/* 从站调用回调函数 */
					if(d->NMT_Slave_Node_Reset_Callback != NULL)
					{
						d->NMT_Slave_Node_Reset_Callback(d);
					}
					setState(d, Initialisation);
				break;

				/* 重新设置节点并切换到初始化 */
				case NMT_Reset_Comunication:
					{
						UNS8 currentNodeId = getNodeId(d);

						/* 从站调用回调函数 */
						if(d->NMT_Slave_Communications_Reset_Callback != NULL)
						{
							d->NMT_Slave_Communications_Reset_Callback(d);
						}
#ifdef CO_ENABLE_LSS
						if(currentNodeId!=d->lss_transfer.nodeID)
						{
							currentNodeId = d->lss_transfer.nodeID;
						}
#endif
						/* 重新设置节点 */
						*d->bDeviceNodeId = 0xFF; 
						setNodeId(d, currentNodeId);
					}
					setState(d, Initialisation);
					break;
			}
		}
	}
}

/* 从站发送引导报文 */
UNS8 slaveSendBootUp(CO_Data* d)
{
  Message m;

#ifdef CO_ENABLE_LSS
  if(*d->bDeviceNodeId == 0xFF)
	{
		return 0;
	}
#endif

  MSG_WAR(0x3407, "Send a Boot-Up msg ", 0);

  {
	  UNS16 tmp = NODE_GUARD << 7 | *d->bDeviceNodeId; 
	  m.cob_id = UNS16_LE(tmp);
  }
  m.rtr = NOT_A_REQUEST;
  m.len = 1;
  m.data[0] = 0x00;

  return canSend(d->canHandle, &m);
}

