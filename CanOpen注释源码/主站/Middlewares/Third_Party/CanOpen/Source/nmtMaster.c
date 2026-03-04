#include "nmtMaster.h"
#include "canfestival.h"
#include "sysdep.h"

/* 主站发送状态改变报文 */
UNS8 masterSendNMTstateChange(CO_Data *d, UNS8 Node_ID, UNS8 cs)
{
  Message m;

  MSG_WAR(0x3501, "Send_NMT cs : ", cs);
  MSG_WAR(0x3502, "    to node : ", Node_ID);

  m.cob_id = 0x0000;
  m.rtr = NOT_A_REQUEST;
  m.len = 2;
  m.data[0] = cs;
  m.data[1] = Node_ID;

  return canSend(d->canHandle,&m);
}

/* 构建并发送询问节点状态报文 */
UNS8 masterSendNMTnodeguard(CO_Data *d, UNS8 nodeId)
{
  Message m;
  
  UNS16 tmp = nodeId | (NODE_GUARD << 7); 
  m.cob_id = UNS16_LE(tmp);
  m.rtr = REQUEST;
  m.len = 0;

  MSG_WAR(0x3503, "Send_NODE_GUARD to node : ", nodeId);

  return canSend(d->canHandle,&m);
}

/* 主站询问节点状态 */
UNS8 masterRequestNodeState(CO_Data *d, UNS8 nodeId)
{
  d->NMTable[nodeId] = Unknown_state;

  if(nodeId == 0) 
	{
    UNS8 i = 0;
    for(i = 0; i < NMT_MAX_NODE_ID; i++) 
		{
      d->NMTable[i] = Unknown_state;
    }
  }
  return masterSendNMTnodeguard(d, nodeId);
}

