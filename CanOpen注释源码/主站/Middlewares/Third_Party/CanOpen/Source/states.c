#include "data.h"
#include "sysdep.h"

/* 切换状态，使能或使能相应报文 */
void switchCommunicationState(CO_Data *d, s_state_communication *newCommunicationState);

/* 获取节点当前状态 */
e_nodeState getState(CO_Data *d)
{
  return d->nodeState;
}

/* 报文处理函数 */
void canDispatch(CO_Data* d, Message *m)
{
	/* 取出COB-ID用于分析功能码 */
	UNS16 cob_id = UNS16_LE(m->cob_id);
	
	/* 判断功能码 */
	switch(cob_id >> 7)
	{
		/* 同步/紧急报文 */
		case SYNC:
			/* 同步报文COB-ID为0x80 */
			if(cob_id == 0x080)
			{
				/* 当前状态下允许同步报文，则进行处理 */
				if(d->CurrentCommunicationState.csSYNC)
					proceedSYNC(d);
			}
			/* 紧急报文COB-ID为0x81-0xFF */
			else
			{
				/* 当前状态下允许紧急报文，则进行处理 */
				if(d->CurrentCommunicationState.csEmergency)
					proceedEMCY(d,m);
			}
			break;
		
		/* 时间报文 */
		/* case TIME_STAMP: */
		
		/* PDO报文 */
		case PDO1tx:
		case PDO1rx:
		case PDO2tx:
		case PDO2rx:
		case PDO3tx:
		case PDO3rx:
		case PDO4tx:
		case PDO4rx:
			/* 当前状态下允许PDO报文，则进行处理 */
			if(d->CurrentCommunicationState.csPDO)
				proceedPDO(d,m);
			break;
		
		/* SDO报文 */
		case SDOtx:
		case SDOrx:
			/* 当前状态下允许SDO报文，则进行处理 */
			if(d->CurrentCommunicationState.csSDO)
				proceedSDO(d,m);
			break;
		
		/* 心跳/节点守护报文 */
		case NODE_GUARD:
			/* 当前状态下允许心跳/节点守护报文，则进行处理 */
			if(d->CurrentCommunicationState.csLifeGuard)
				proceedNODE_GUARD(d,m);
			break;
			
		/* 改变节点状态报文 */
		case NMT:
			/* 用于主站改变从站状态，所以从站才会收到 */
			if(*(d->iam_a_slave))
			{
				proceedNMTstateChange(d,m);
			}
      break;
			
#ifdef CO_ENABLE_LSS
		case LSS:
			if(!d->CurrentCommunicationState.csLSS)
				break;
			
			if((*(d->iam_a_slave)) && cob_id == MLSS_ADRESS)
			{
				proceedLSS_Slave(d,m);
			}
			else if(!(*(d->iam_a_slave)) && cob_id == SLSS_ADRESS)
			{
				proceedLSS_Master(d,m);
			}
			break;
#endif
	}
}

/* 使能或失能相应报文 */
#define StartOrStop(CommType, FuncStart, FuncStop) \
	if(newCommunicationState->CommType && d->CurrentCommunicationState.CommType == 0){\
		MSG_WAR(0x9999,#FuncStart, 9999);\
		d->CurrentCommunicationState.CommType = 1;\
		FuncStart;\
	}else if(!newCommunicationState->CommType && d->CurrentCommunicationState.CommType == 1){\
		MSG_WAR(0x9999,#FuncStop, 9999);\
		d->CurrentCommunicationState.CommType = 0;\
		FuncStop;\
	}
#define None

/* 切换状态，使能或使能相应报文 */
void switchCommunicationState(CO_Data* d, s_state_communication *newCommunicationState)
{
#ifdef CO_ENABLE_LSS
	StartOrStop(csLSS,	startLSS(d),	stopLSS(d))
#endif
	StartOrStop(csSDO, None, resetSDO(d))
	StartOrStop(csSYNC,	startSYNC(d),	stopSYNC(d))
	StartOrStop(csLifeGuard,	lifeGuardInit(d),	lifeGuardStop(d))
	StartOrStop(csEmergency,	emergencyInit(d),	emergencyStop(d)) 
	StartOrStop(csPDO,	PDOInit(d),	PDOStop(d))
	StartOrStop(csBoot_Up,	None,	slaveSendBootUp(d))
}

/* 设置节点状态 */
UNS8 setState(CO_Data *d, e_nodeState newState)
{
	/* 检查一下状态是否变化 */
	/* 不同的状态下，允许不同的报文，随着状态的变化启动或者停止某些报文的使用 */
	if(newState != d->nodeState)
	{
		/* 判断状态 */
		switch(newState)
		{
			/* 初始化状态 */
			case Initialisation:
			{
				/* 初始化状态下只允许Boot_Up报文(LifeGuard报文的一种) */
				s_state_communication newCommunicationState = {1, 0, 0, 0, 0, 0, 0};
				/* 更新当前状态 */
				d->nodeState = Initialisation;
				/* 切换状态，使能或使能相应报文 */
				switchCommunicationState(d, &newCommunicationState);
				/* 调用钩子函数 */
				(*d->initialisation)(d);				
			}

			/* 预运行状态 */
			case Pre_operational:
			{
				/* 预运行状态下支持SDO报文，紧急报文，同步报文，心跳/节点守护报文、LSS报文 */
				s_state_communication newCommunicationState = {0, 1, 1, 1, 1, 0, 1};
				/* 更新当前状态 */
				d->nodeState = Pre_operational;
				/* 切换状态，使能或使能相应报文 */
				switchCommunicationState(d, &newCommunicationState);
        /* 调用钩子函数 */
				(*d->preOperational)(d);
			}
			break;
			
			/* 运行状态 */
			case Operational:
				/* 不允许直接从初始状态切换到运行状态。初始状态必须经过预运行状态之后，才能切换到运行状态 */
				if(d->nodeState == Initialisation) 
					return 0xFF;
				
				{
					/* 运行状态下支持SDO报文，紧急报文，同步报文，心跳/节点守护报文、PDO报文 */
					s_state_communication newCommunicationState = {0, 1, 1, 1, 1, 1, 0};
					/* 更新当前状态 */
					d->nodeState = Operational;
					/* 切换状态，使能或使能相应报文 */
					switchCommunicationState(d, &newCommunicationState);
					/* 调用钩子函数 */
					(*d->operational)(d);
				}
				break;
						
			case Stopped:
				/* 不允许从初始状态直接切换到停止状态。初始状态必须经过预运行状态之后，才能切换到停止状态 */
				if(d->nodeState == Initialisation) 
					return 0xFF;
				
				{
					/* 停止状态下支持PDO报文和LSS报文 */
					s_state_communication newCommunicationState = {0, 0, 0, 0, 1, 0, 1};
					/* 更新当前状态 */
					d->nodeState = Stopped;
					/* 切换状态，使能或使能相应报文 */
					switchCommunicationState(d, &newCommunicationState);
					/* 调用钩子函数 */
					(*d->stopped)(d);
				}
			break;
			
			default:
				return 0xFF;
		}
	}
	
	/* 返回节点当前状态 */
  return d->nodeState;  
}

/* 获取节点ID */
UNS8 getNodeId(CO_Data* d)
{
  return *d->bDeviceNodeId;
}

/* 设置节点ID */  
void setNodeId(CO_Data *d, UNS8 nodeId)
{
	/* 第一个SDO服务器在字典中的下标 */
  UNS16 offset = d->firstIndex->SDO_SVR;
  
#ifdef CO_ENABLE_LSS
  d->lss_transfer.nodeID=nodeId;
  if(nodeId==0xFF){
  	*d->bDeviceNodeId = nodeId;
  	return;
  }
  else
#endif
	
	/* CanOpen规定，主站节点号为0，从站节点号为1-127 */
  if(!(nodeId > 0 && nodeId <= 127))
	{
	  MSG_WAR(0x2D01, "Invalid NodeID",nodeId);
	  return;
  }

	/* 检查SDO服务器是否在字典中已经被配置 */
	/* 如果配置了，则设置一下子索引中的值 */
  if(offset)
	{
		/* 接收SDO报文功能码为1100(即COB-ID为0x601-0x67F)，所以客户端->服务器用的COB-ID为0x600+从站节点号 */
    if((*(UNS32*)d->objdict[offset].pSubindex[1].pObject == 0x600 + *d->bDeviceNodeId) || (*d->bDeviceNodeId == 0xFF))
		{
      *(UNS32*)d->objdict[offset].pSubindex[1].pObject = 0x600 + nodeId;
    }
    /* 发送SDO报文功能码为1011(即COB-ID为0x6581-0x5FF)，所以客户端->服务器用的COB-ID为0x580+从站节点号 */
    if((*(UNS32*)d->objdict[offset].pSubindex[2].pObject == 0x580 + *d->bDeviceNodeId)||(*d->bDeviceNodeId == 0xFF))
		{
      *(UNS32*)d->objdict[offset].pSubindex[2].pObject = 0x580 + nodeId;
    }
  }

  {
    UNS8 i = 0;
		/* 第一个接收PDO在字典中的下标 */
    UNS16 offset = d->firstIndex->PDO_RCV;
		/* 最后一个接收PDO在字典中的下标 */
    UNS16 lastIndex = d->lastIndex->PDO_RCV;
		/* CanOpen一共提供了四种PDO报文，对应的四种接收PDO报文功能码为0100、0110、1000、1010(即COB-ID为0x200、0x300、0x400、0x500) */
    UNS32 cobID[] = {0x200, 0x300, 0x400, 0x500};
		
		/* 检查接收PDO报文是否在CanOpen字典中被配置 */
		/* 如果被配置了，则设置一下子索引中的值 */
    if(offset)
		{
			/* 一个从站最多配置4个PDO报文。如果不够用的话，需要修改源码来借用其他节点的PDO报文，使用更多的COB-ID */
			while((offset <= lastIndex) && (i < 4)) 
			{
				/* 主站的发送PDO对应着从站的接收PDO，从站的接收PDO为功能码加上节点号 */
				if((*(UNS32*)d->objdict[offset].pSubindex[1].pObject == cobID[i] + *d->bDeviceNodeId) || (*d->bDeviceNodeId == 0xFF))
				{
					*(UNS32*)d->objdict[offset].pSubindex[1].pObject = cobID[i] + nodeId;
				}
				i++;
				offset++;
			}
		}
  }

  {
    UNS8 i = 0;
		/* 第一个发送PDO在字典中的下标 */
    UNS16 offset = d->firstIndex->PDO_TRS;
		/* 最后一个发送PDO在字典中的下标 */
    UNS16 lastIndex = d->lastIndex->PDO_TRS;
		/* CanOpen一共提供了四种PDO报文，对应的四种接收PDO报文功能码为0011、0101、0111、1001(即COB-ID为0x180、0x280、0x380、0x480) */
    UNS32 cobID[] = {0x180, 0x280, 0x380, 0x480};

		/* 检查发送PDO报文是否在CanOpen字典中被配置 */
		/* 如果被配置了，则设置一下子索引中的值 */
    if(offset)
		{
			/* 一个从站最多配置4个PDO报文。如果不够用的话，需要修改源码来借用其他节点的PDO报文，使用更多的COB-ID */
			while((offset <= lastIndex) && (i < 4)) 
			{
				/* 主站的接收PDO对应着从站的发送PDO，从站的发送PDO为功能码加上节点号 */
				if((*(UNS32*)d->objdict[offset].pSubindex[1].pObject == cobID[i] + *d->bDeviceNodeId) || (*d->bDeviceNodeId == 0xFF))
				{
					*(UNS32*)d->objdict[offset].pSubindex[1].pObject = cobID[i] + nodeId;
				}
				i++;
				offset++;
			}
		}
  }

  /* 更新该从站紧急报文的COB-ID */
  if((*d->error_cobid == *d->bDeviceNodeId + 0x80) || (*d->bDeviceNodeId == 0xFF))
    *d->error_cobid = nodeId + 0x80;

  /* 更新该从站节点ID */
  *d->bDeviceNodeId = nodeId;
}

/* 设备进入初始化状态钩子函数 */
void _initialisation(CO_Data* d)
{

}

/* 设备进入预运行状态钩子函数 */
void _preOperational(CO_Data* d)
{
	/* 主站进入预运行状态，向所有从站发出复位节点报文 */
	if(!(*(d->iam_a_slave)))
	{
		masterSendNMTstateChange(d, 0, NMT_Reset_Node);
	}
}

/* 设备进入运行状态钩子函数 */
void _operational(CO_Data* d)
{

}

/* 设备进入停止状态钩子函数 */
void _stopped(CO_Data* d)
{

}
