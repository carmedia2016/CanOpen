#include "pdo.h"
#include "objacces.h"
#include "canfestival.h"
#include "sysdep.h"

/* 构建PDO数据包 */
UNS8 buildPDO(CO_Data *d, UNS8 numPdo, Message *pdo)
{
	/* 算出该TPDO通讯参数和映射参数 */
  const indextable *TPDO_com = d->objdict + d->firstIndex->PDO_TRS + numPdo;
  const indextable *TPDO_map = d->objdict + d->firstIndex->PDO_TRS_MAP + numPdo;

  UNS8 prp_j = 0x00;
  UNS32 offset = 0x00000000;
	/* 该TPDO映射参数的子索引数 */
  const UNS8 *pMappingCount = (UNS8 *)TPDO_map->pSubindex[0].pObject;

	/* 该传输通道对应的COB-ID */
  pdo->cob_id = (UNS16)UNS16_LE(*(UNS32*)TPDO_com->pSubindex[1].pObject & 0x7FF);
	/* 数据帧 */
  pdo->rtr = NOT_A_REQUEST;

  MSG_WAR(0x3009, "  PDO CobId is : ", *(UNS32 *) TPDO_com->pSubindex[1].pObject);
  MSG_WAR(0x300D, "  Number of objects mapped : ", *pMappingCount);

	/* 将所有子索引中的数据取出来放到PDO数据包中 */
  do
	{
		UNS8 dataType;
		UNS8 tmp[] = { 0, 0, 0, 0, 0, 0, 0, 0 };

		/* 该PDO通道映射参数的子索引值，即映射地址和数据位数 */
		UNS32 *pMappingParameter = (UNS32 *)TPDO_map->pSubindex[prp_j + 1].pObject;
		/* 取出映射参数映射的索引 */
		UNS16 index = (UNS16)((*pMappingParameter) >> 16);
		/* 取出映射参数映射数据的位数 */
		UNS32 Size = (UNS32)(*pMappingParameter & (UNS32) 0x000000FF);

		/* 一个PDO报文最多传输64位，即8字节 */
		if(Size && ((offset + Size) <= 64))
		{
			/* 将位数转换为字节数 */
			UNS32 ByteSize = 1 + ((Size - 1) >> 3);
			/* 取出映射参数映射的子索引数 */
			UNS8 subIndex = (UNS8)(((*pMappingParameter) >> (UNS8) 8) & (UNS32) 0x000000FF);

			MSG_WAR(0x300F, "  got mapping parameter : ", *pMappingParameter);
			MSG_WAR(0x3050, "    at index : ", TPDO_map->index);
			MSG_WAR(0x3051, "    sub-index : ", prp_j + 1);

			/* 从该索引、子索引中取出值 */
			if(getODentry(d, index, subIndex, tmp, &ByteSize, &dataType, 0) != OD_SUCCESSFUL)
			{
				MSG_ERR (0x1013, " Couldn't find mapped variable at index-subindex-size : ", (UNS32)(*pMappingParameter));
				return 0xFF;
			}

			/* 将取出来的值放到PDO报文中 */
			CopyBits((UNS8)Size, ((UNS8 *)tmp), 0, 0, (UNS8 *)&pdo->data[offset >> 3], (UNS8)(offset % 8), 0);

			/* 更新一下字节数 */
			offset += Size;
		}
		prp_j++;
	}
  while(prp_j < *pMappingCount);

	/* PDO发送字节数 */
  pdo->len = (UNS8)(1 + ((offset - 1) >> 3));

  MSG_WAR(0x3015, "  End scan mapped variable", 0);

  return 0;
}

/* 发送一个PDO远程请求 */
UNS8 sendPDOrequest(CO_Data *d, UNS16 RPDOIndex)
{
  UNS16 *pwCobId;
	
	/* 第一个RPDO通讯参数在字典中的下标 */
  UNS16 offset = d->firstIndex->PDO_RCV;
	/* 最后一个RPDO通讯参数在字典中的下标 */
  UNS16 lastIndex = d->lastIndex->PDO_RCV;

	/* 检查一下该状态下是否允许发送PDO报文 */
  if(!d->CurrentCommunicationState.csPDO)
  {
		return 0;
  }

  MSG_WAR(0x3930, "sendPDOrequest RPDO Index : ", RPDOIndex);

	/* 检查该接收PDO是否在字典中被配置 */
	/* 并且该接收PDO的索引为必须大于0x140 */
  if(offset && RPDOIndex >= 0x1400)
	{
		/* 通过索引值算出PDO通道 */
		offset += RPDOIndex - 0x1400;
		/* 检查该通道是否被配置该通道 */
		if(offset <= lastIndex)
		{
			/* 取出该接收PDO的COB-ID */
			pwCobId = d->objdict[offset].pSubindex[1].pObject;

			MSG_WAR(0x3930, "sendPDOrequest cobId is : ", *pwCobId);
			
			/* 组建并发送该请求 */
			{
				Message pdo;
				pdo.cob_id = UNS16_LE(*pwCobId);
				pdo.rtr = REQUEST;
				pdo.len = 0;
				return canSend (d->canHandle, &pdo);
			}
		}
	}
  MSG_ERR (0x1931, "sendPDOrequest : RPDO Index not found : ", RPDOIndex);
  return 0xFF;
}

/* PDO报文处理函数 */
UNS8 proceedPDO(CO_Data * d, Message * m)
{
  UNS8 numPdo;
  UNS8 numMap;
  UNS8 *pMappingCount = NULL;
  UNS32 *pMappingParameter = NULL;
  UNS8 *pTransmissionType = NULL;
  UNS16 *pwCobId = NULL;
  UNS8 Size;
  UNS8 offset;
  UNS8 status;
  UNS32 objDict;
  UNS16 offsetObjdict;
  UNS16 lastIndex;

  status = state2;

  MSG_WAR(0x3935, "proceedPDO, cobID : ", (UNS16_LE(m->cob_id) & 0x7ff));
  offset = 0x00;
  numPdo = 0;
  numMap = 0;
	
	/* 数据帧 */
  if((*m).rtr == NOT_A_REQUEST)
	{
		/* 第一个接收PDO在字典中的下标 */
		offsetObjdict = d->firstIndex->PDO_RCV;
		/* 最后一个接收PDO在字典中的下标 */
		lastIndex = d->lastIndex->PDO_RCV;

		/* 检查接收PDO在字典中是否被配置 */
		if(offsetObjdict)
		{
			/* 轮询所有接收PDO通道 */
			while(offsetObjdict <= lastIndex)
			{
				switch(status)
				{
					case state2:
						/* 取出该接收PDO通道cob-id */
						pwCobId = d->objdict[offsetObjdict].pSubindex[1].pObject;
						/* 判断cob-id和字典中设置的是否吻合 */
						/* 吻合的话进行处理，否则检查下一个通道 */
						if(*pwCobId == UNS16_LE(m->cob_id))
						{
							status = state4;
							MSG_WAR(0x3936, "cobId found at index ", 0x1400 + numPdo);
							break;
						}
						else
						{
							numPdo++;
							offsetObjdict++;
							status = state2;
							break;
						}

					case state4:
						/* 第一个接收PDO映射在字典中的下标 */
						offsetObjdict = d->firstIndex->PDO_RCV_MAP;
						/* 最后一个接收PDO映射在字典中的下标 */
						lastIndex = d->lastIndex->PDO_RCV_MAP;
						/* 该接收PDO映射参数子索引数 */
						pMappingCount = (UNS8 *)(d->objdict + offsetObjdict + numPdo)->pSubindex[0].pObject;
						numMap = 0;
						/* 将接收到的数据一个个填到映射参数映射的索引中 */
						while(numMap < *pMappingCount)
						{
							UNS8 tmp[] = {0, 0, 0, 0, 0, 0, 0, 0};
							UNS32 ByteSize;
							/* 取出映射参数 */
							pMappingParameter = (UNS32 *)(d->objdict + offsetObjdict + numPdo)->pSubindex[numMap + 1].pObject;
							if(pMappingParameter == NULL)
							{
								MSG_ERR(0x1937, "Couldn't get mapping parameter : ", numMap + 1);
								return 0xFF;
							}
							
							/* 映射参数后8位表示位数 */
							Size = (UNS8)(*pMappingParameter & (UNS32) 0x000000FF);

							/* 检查发过来的位数够不够填 */
							if(Size && ((offset + Size) <= (m->len << 3)))
							{
								/* 将接受到的数据先拷贝出来 */
								CopyBits(Size, (UNS8 *)&m->data[offset >> 3], offset % 8, 0, ((UNS8 *)tmp), 0, 0);
								ByteSize = (UNS32)(1 + ((Size - 1) >> 3));

								/* 把拷贝出来的数据填到映射参数映射的地方 */
								objDict = setODentry(d, (UNS16)((*pMappingParameter) >> 16), (UNS8)(((*pMappingParameter) >> 8) & 0xFF), tmp, &ByteSize, 0);
								if(objDict != OD_SUCCESSFUL)
								{
									MSG_ERR(0x1938, "error accessing to the mapped var : ", numMap + 1);
									MSG_WAR(0x2939, "         Mapped at index : ", (*pMappingParameter) >> 16);
									MSG_WAR (0x2940, "                subindex : ", ((*pMappingParameter) >> 8) & 0xFF);
									return 0xFF;
								}

								MSG_WAR(0x3942, "Variable updated by PDO cobid : ", UNS16_LE(m->cob_id));
								MSG_WAR (0x3943, "         Mapped at index : ", (*pMappingParameter) >> 16);
								MSG_WAR (0x3944, "                subindex : ", ((*pMappingParameter) >> 8) & 0xFF);
								offset += Size;
							}
							numMap++;
						}
						
						/* 有些节点是事件周期触发的，主站要为这些节点设个定时事件，一旦超时就触发回调函数 */
						if(d->RxPDO_EventTimers)
						{
							TIMEVAL EventTimerDuration = *(UNS16 *)d->objdict[offsetObjdict].pSubindex[5].pObject;
							if(EventTimerDuration)
							{
								DelAlarm(d->RxPDO_EventTimers[numPdo]);
								d->RxPDO_EventTimers[numPdo] = SetAlarm(d, numPdo, d->RxPDO_EventTimers_Handler,
								MS_TO_TIMEVAL(EventTimerDuration), 0);
							}
						}
						return 0;
				}
			}
		}
	}
	/* 远程帧 */
  else if((*m).rtr == REQUEST)
	{
		MSG_WAR(0x3946, "Receive a PDO request cobId : ", UNS16_LE(m->cob_id));
		status = state1;
		
		/* 第一个发送PDO在字典中的下标 */
		offsetObjdict = d->firstIndex->PDO_TRS;
		/* 最后一个发送PDO在字典中的下标 */
		lastIndex = d->lastIndex->PDO_TRS;
		/* 检查发送PDO在字典中是否被配置 */
		if(offsetObjdict)
		{
			/* 遍历所有PDO通道，看一下有没有和该请求对应的 */
			while(offsetObjdict <= lastIndex)
			{
				switch(status)
				{
					case state1:
						/* 对比一下该数据包和接收PDO的COB-ID是否相同 */
						pwCobId = (d->objdict + offsetObjdict)->pSubindex[1].pObject;
						if(*pwCobId == UNS16_LE(m->cob_id))
						{
							status = state4;
							break;
						}
						else
						{
							numPdo++;
							offsetObjdict++;
						}
						status = state1;
						break;

					case state4:
						/* 看一下该PDO的类型 */
						pTransmissionType = (UNS8 *)d->objdict[offsetObjdict].pSubindex[2].pObject;
						/* 如果是远程异步请求，直接发送PDO报文 */
						if(*pTransmissionType == TRANS_RTR)
						{
							status = state5;
							break;
						}
						/* 如果是远程同步类型，检查一下数据包是否准备好，如果准备好了，直接上传准备好的报文 */
						else if(*pTransmissionType == TRANS_RTR_SYNC)
						{
							if(d->PDO_status[numPdo].transmit_type_parameter & PDO_RTR_SYNC_READY)
							{
								canSend(d->canHandle, &d->PDO_status[numPdo].last_message);
								return 0;
							}
							/* 如果没准备好，直接构建并上传报文 */
							else
							{
								MSG_ERR (0x1947, "Not ready RTR_SYNC TPDO send current data : ", UNS16_LE(m->cob_id));
								status = state5;
							}
							break;
						}
						/* 如果是特定事件类型，重新设置事件定时器 */
						else if((*pTransmissionType == TRANS_EVENT_PROFILE) || (*pTransmissionType == TRANS_EVENT_SPECIFIC))
						{
							d->PDO_status[numPdo].event_timer = DelAlarm (d->PDO_status[numPdo].event_timer);
							d->PDO_status[numPdo].inhibit_timer = DelAlarm (d->PDO_status[numPdo].inhibit_timer);
							d->PDO_status[numPdo].transmit_type_parameter &= ~PDO_INHIBITED;
							PDOEventTimerAlarm(d, numPdo);
							return 0;
						}
						else
						{
							MSG_WAR (0x2947, "PDO is not to send on request : ", UNS16_LE(m->cob_id));
							return 0xFF;
						}

					case state5:
					{
						/* 构建并上报报文 */
						Message pdo;
						if(buildPDO(d, numPdo, &pdo))
						{
							MSG_ERR (0x1948, " Couldn't build TPDO number : ", numPdo);
							return 0xFF;
						}
						canSend (d->canHandle, &pdo);
						return 0;
					}
				}
			}
		}
  }

  return 0;
}

/* 将数据从源地址拷贝到目标地址 */
void CopyBits(UNS8 NbBits, UNS8 *SrcByteIndex, UNS8 SrcBitIndex, UNS8 SrcBigEndian, UNS8 *DestByteIndex, UNS8 DestBitIndex, UNS8 DestBigEndian)
{
  while(NbBits > 0)
	{
		INTEGER8 Vect = DestBitIndex - SrcBitIndex;

		UNS8 Aligned = Vect > 0 ? *SrcByteIndex << Vect : *SrcByteIndex >> -Vect;

		UNS8 BoudaryLimit = (Vect > 0 ? 8 - DestBitIndex : 8 - SrcBitIndex);
		UNS8 BitsToCopy = BoudaryLimit > NbBits ? NbBits : BoudaryLimit;

		UNS8 Mask = ((0xff << (DestBitIndex + BitsToCopy)) | (0xff >> (8 - DestBitIndex)));

		UNS8 Filtered = Aligned & ~Mask;

		*DestByteIndex &= Mask;

		*DestByteIndex |= Filtered;

		if((SrcBitIndex += BitsToCopy) > 7)
		{
			SrcBitIndex = 0;
			SrcByteIndex += (SrcBigEndian ? -1 : 1);
		}

		if((DestBitIndex += BitsToCopy) > 7)
		{
			DestBitIndex = 0;
			DestByteIndex += (DestBigEndian ? -1 : 1);
		}

		NbBits -= BitsToCopy;
	}
}

/* 发送PDO报文 */
static void sendPdo(CO_Data * d, UNS32 pdoNum, Message * pdo)
{
	/* 存储本次PDO消息，用于下一次发送前对比 */
  d->PDO_status[pdoNum].last_message = *pdo;
  MSG_WAR(0x396D, "sendPDO cobId :", UNS16_LE(pdo->cob_id));
  MSG_WAR(0x396E, "     Nb octets  : ", pdo->len);

  canSend(d->canHandle, pdo);
}

/* 事件触发发送PDO */
UNS8 sendPDOevent(CO_Data * d)
{
	/* 检查事件类型，判断是否需要发送PDO报文 */
  return _sendPDOevent(d, 0);
}

/* 构建并发送一次PDO报文 */
UNS8 sendOnePDOevent(CO_Data *d, UNS8 pdoNum)
{
  UNS16 offsetObjdict;
  Message pdo;
	
	/* 当前状态允许PDO报文，并且该PDO不处于禁止状态 */
  if(!d->CurrentCommunicationState.csPDO || (d->PDO_status[pdoNum].transmit_type_parameter & PDO_INHIBITED))
	{
		return 0;
	}

	/* 计算出该PDO在字典中的下标 */
  offsetObjdict = (UNS16)(d->firstIndex->PDO_TRS + pdoNum);

  MSG_WAR(0x3968, "  PDO is on EVENT. Trans type : ", *((UNS8 *) d->objdict[offsetObjdict].pSubindex[2].pObject));
  
	/* 清空PDO报文结构体 */
  memset(&pdo, 0, sizeof(pdo));
  /* 构建PDO报文 */
	if(buildPDO(d, pdoNum, &pdo))
  {
		MSG_ERR (0x3907, " Couldn't build TPDO number : ", pdoNum);
		return 0;
	}

	/* 对比一下该PDO报文与上一次发送的报文是否相同，如果相同就不要发送了 */
  if(d->PDO_status[pdoNum].last_message.cob_id == pdo.cob_id && d->PDO_status[pdoNum].last_message.len == pdo.len && memcmp(d->PDO_status[pdoNum].last_message.data, pdo.data, 8) == 0)
  {
		return 0;
	}
  else
  {
		TIMEVAL EventTimerDuration;
		TIMEVAL InhibitTimerDuration;

		MSG_WAR(0x306A, "Changes TPDO number : ", pdoNum);
		
		/* 事件定时时间 */
		EventTimerDuration = *(UNS16 *)d->objdict[offsetObjdict].pSubindex[5].pObject;
		/* 禁止时间 */
		InhibitTimerDuration = *(UNS16 *)d->objdict[offsetObjdict].pSubindex[3].pObject;
		/* 检查事件定时时间是否在字典中被配置 */
		if(EventTimerDuration)
		{
			/* 重启定时事件 */
			DelAlarm(d->PDO_status[pdoNum].event_timer);
			d->PDO_status[pdoNum].event_timer = SetAlarm(d, pdoNum, &PDOEventTimerAlarm, MS_TO_TIMEVAL(EventTimerDuration), 0);
		}
		/* 检查禁止定时时间是否在字典中被配置 */
		if(InhibitTimerDuration)
		{
			/* 重启禁止定时事件 */
			DelAlarm (d->PDO_status[pdoNum].inhibit_timer);
			d->PDO_status[pdoNum].inhibit_timer = SetAlarm(d, pdoNum, &PDOInhibitTimerAlarm, US_TO_TIMEVAL(InhibitTimerDuration * 100), 0);
			/* 将该PDO通道设为禁止状态 */
			d->PDO_status[pdoNum].transmit_type_parameter |= PDO_INHIBITED;
		}

		/* 发送PDO报文 */
		sendPdo(d, pdoNum, &pdo);
	}
	return 1;
}

/* PDO事件定时器回调函数 */
void PDOEventTimerAlarm(CO_Data * d, UNS32 pdoNum)
{
  /* 将PDO通道事件定时器清空 */
  d->PDO_status[pdoNum].event_timer = TIMER_NONE;
  /* 将上一次消息cob-id清空 */
  d->PDO_status[pdoNum].last_message.cob_id = 0;
	/* 构建并发送一次PDO消息 */
  sendOnePDOevent(d, (UNS8)pdoNum);
}

/* PDO禁止时间回调函数 */
void PDOInhibitTimerAlarm(CO_Data *d, UNS32 pdoNum)
{
  /* 将PDO通道禁止定时器清空 */
  d->PDO_status[pdoNum].inhibit_timer = TIMER_NONE;
  /* 将该通道的禁止状态取消 */
  d->PDO_status[pdoNum].transmit_type_parameter &= ~PDO_INHIBITED;
	/* 构建并发送一次PDO消息 */
  sendOnePDOevent(d, (UNS8)pdoNum);
}

/* 接收超时回调函数 */
void _RxPDO_EventTimers_Handler(CO_Data *d, UNS32 pdoNum)
{
}

/* 检查事件类型，判断是否需要发送PDO报文 */
UNS8 _sendPDOevent(CO_Data *d, UNS8 isSyncEvent)
{
  UNS8 pdoNum = 0x00;
  UNS8 *pTransmissionType = NULL;
  UNS8 status = state3;
	/* 第一个TPDO通讯参数在字典中的下标 */
  UNS16 offsetObjdict = d->firstIndex->PDO_TRS;
	/* 第一个TPDO映射参数在字典中的下标 */
  UNS16 offsetObjdictMap = d->firstIndex->PDO_TRS_MAP;
	/* 最后一个TPDO通讯参数在字典中的下标 */
  UNS16 lastIndex = d->lastIndex->PDO_TRS;

	/* 判断当前状态是否允许PDO报文 */
  if(!d->CurrentCommunicationState.csPDO)
  {
		return 0;
	}

  /* 检查一下发送PDO在字典中是否被配置 */
  if(offsetObjdict)
	{
		Message pdo;
		memset(&pdo, 0, sizeof(pdo));
		while (offsetObjdict <= lastIndex)
		{
			switch(status)
			{
				case state3:
					/* COB-ID，最高位为1不合法 */
					if(*(UNS32 *)d->objdict[offsetObjdict].pSubindex[1].pObject & 0x80000000)
					{
						MSG_WAR(0x3960, "Not a valid PDO ", 0x1800 + pdoNum);
						status = state11;
						break;
					}
					
					/* 取出该PDO报文的触发方式 */
					pTransmissionType = (UNS8 *)d->objdict[offsetObjdict].pSubindex[2].pObject;
					MSG_WAR(0x3962, "Reading PDO at index : ", 0x1800 + pdoNum);

					/* 同步周期PDO，并且达到了同步次数，则构建PDO报文并发送出去 */
					if(isSyncEvent && (*pTransmissionType >= TRANS_SYNC_MIN) && (*pTransmissionType <= TRANS_SYNC_MAX) && (++d->PDO_status[pdoNum].transmit_type_parameter == *pTransmissionType))
					{
						/* 清空同步次数 */
						d->PDO_status[pdoNum].transmit_type_parameter = 0;
						MSG_WAR(0x3964, "  PDO is on SYNCHRO. Trans type : ", *pTransmissionType);
						/* 清空PDO报文 */
						memset(&pdo, 0, sizeof(pdo));
						/* 构建PDO报文，准备发送 */
						if(buildPDO(d, pdoNum, &pdo))
						{
							MSG_ERR(0x1906, " Couldn't build TPDO number : ", pdoNum);
							status = state11;
							break;
						}
						status = state5;
					}
					/* 远程同步PDO，构建好报文，并将PDO状态设为就绪，等待TRANS_RTR_SYNC报文的到来 */
					else if(isSyncEvent && (*pTransmissionType == TRANS_RTR_SYNC))
					{
						/* 构建PDO报文 */
						if(buildPDO(d, pdoNum, &d->PDO_status[pdoNum].last_message))
						{
							MSG_ERR(0x1966, " Couldn't build TPDO number : ", pdoNum);
							d->PDO_status[pdoNum].transmit_type_parameter &= ~PDO_RTR_SYNC_READY;
						}
						else
						{
							/* 将PDO状态置为就绪 */
							d->PDO_status[pdoNum].transmit_type_parameter |= PDO_RTR_SYNC_READY;
						}
						status = state11;
						break;
					}
					/* 直接构建PDO报文并发送 */
					else if((isSyncEvent && (*pTransmissionType == TRANS_SYNC_ACYCLIC)) ||	/* 同步非周期 */
									(!isSyncEvent && (*pTransmissionType == TRANS_EVENT_PROFILE || *pTransmissionType == TRANS_EVENT_SPECIFIC) && /* 异步PDO，制造商特定事件或设备子协议特定事件 */
																	 !(d->PDO_status[pdoNum].transmit_type_parameter & PDO_INHIBITED)))	/* 该PDO未处于禁止状态 */
					{
						sendOnePDOevent(d, pdoNum);
						status = state11;
					}
					else
					{
						MSG_WAR (0x306C, "  PDO is not on EVENT or synchro or not at this SYNC. Trans type : ", *pTransmissionType);
						status = state11;
					}
					break;
				
				/* 发送PDO报文 */
				case state5:
					sendPdo(d, pdoNum, &pdo);
					status = state11;
					break;
				
				case state11:
					pdoNum++;
					offsetObjdict++;
					offsetObjdictMap++;
					MSG_WAR(0x3970, "next pdo index : ", pdoNum);
					status = state3;
					break;

				default:
					MSG_ERR (0x1972, "Unknown state has been reached :", status);
					return 0xFF;
			}
		}
	}
  return 0;
}

/* 重启TPDO通讯参数回调函数 */
UNS32 TPDO_Communication_Parameter_Callback(CO_Data *d, const indextable *OD_entry, UNS8 bSubindex)
{
	/* 检查当前运行状态下是否允许PDO报文 */
  if(d->CurrentCommunicationState.csPDO)
	{
    switch (bSubindex)
		{
			case 2:
			case 3:
			case 5:
			{
				const indextable *TPDO_com = d->objdict + d->firstIndex->PDO_TRS;
				UNS8 numPdo = (UNS8)(OD_entry - TPDO_com);

				d->PDO_status[numPdo].event_timer = DelAlarm (d->PDO_status[numPdo].event_timer);
				d->PDO_status[numPdo].inhibit_timer = DelAlarm (d->PDO_status[numPdo].inhibit_timer);
				d->PDO_status[numPdo].transmit_type_parameter = 0;
				PDOEventTimerAlarm(d, numPdo);
				return 0;
			}

			default:
				break;
		}
	}
  return 0;
}

/* PDO初始化 */
void PDOInit(CO_Data *d)
{
	/* TPDO1映射参数索引(PDO映射参数索引为0x1801-0x1804) */
	UNS16 pdoIndex = 0x1800;

	/* 第一个TPDO在字典中的下标 */
  UNS16 offsetObjdict = d->firstIndex->PDO_TRS;
	/* 最后一个TPDO在字典中的下标 */
  UNS16 lastIndex = d->lastIndex->PDO_TRS;
	
	/* 检查一下发送PDO在字典中是否被配置 */
  if(offsetObjdict)
	{
		/* 遍历已配置的所以发送PDO通讯参数索引 */
    while(offsetObjdict <= lastIndex)
		{
			UNS32 errorCode;
			ODCallback_t *CallbackList;
			
			/* 取出通讯参数中子索引回调函数指针，并将回调函数设为TPDO_Communication_Parameter_Callback */
			scanIndexOD(d, pdoIndex, &errorCode, &CallbackList);
			if(errorCode == OD_SUCCESSFUL && CallbackList)
			{
				CallbackList[2] = &TPDO_Communication_Parameter_Callback;
				CallbackList[3] = &TPDO_Communication_Parameter_Callback;
				CallbackList[5] = &TPDO_Communication_Parameter_Callback;
			}
			pdoIndex++;
			offsetObjdict++;
		}
	}
	
	/* 发送一次PDO非同步事件 */
  _sendPDOevent(d, 0);
}

/* PDO停止 */
void PDOStop(CO_Data * d)
{
	UNS8 pdoNum = 0x00;
	/* 第一个TPDO在字典中的下标 */
	UNS16 offsetObjdict = d->firstIndex->PDO_TRS;
	/* 最后一个TPDO在字典中的下标 */
	UNS16 lastIndex = d->lastIndex->PDO_TRS;
	
	/* 检查一下发送PDO在字典中是否被配置 */
	if(offsetObjdict)
	{
		/* 遍历已配置的所以发送PDO通讯参数索引 */
		while(offsetObjdict <= lastIndex)
		{
			/* 删除PDO事件定时器回调函数 */
			d->PDO_status[pdoNum].event_timer = DelAlarm(d->PDO_status[pdoNum].event_timer);
			/* 删除PDO禁止定时器回调函数 */
			d->PDO_status[pdoNum].inhibit_timer = DelAlarm (d->PDO_status[pdoNum].inhibit_timer);
			/* 同步次数清0 */
			d->PDO_status[pdoNum].transmit_type_parameter = 0;
			/* 最近一个数据包COB-ID清0 */
			d->PDO_status[pdoNum].last_message.cob_id = 0;
			pdoNum++;
			offsetObjdict++;
		}
	}
}
