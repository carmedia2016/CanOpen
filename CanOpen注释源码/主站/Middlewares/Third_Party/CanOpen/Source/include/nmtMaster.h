#ifndef __nmtMaster_h__
#define __nmtMaster_h__
#include "data.h"

/* 主站发送状态改变报文 */
UNS8 masterSendNMTstateChange(CO_Data* d, UNS8 nodeId, UNS8 cs);

/* 构建并发送询问节点状态报文 */
UNS8 masterSendNMTnodeguard(CO_Data* d, UNS8 nodeId);

/* 主站询问节点状态 */
UNS8 masterRequestNodeState(CO_Data* d, UNS8 nodeId);

#endif
