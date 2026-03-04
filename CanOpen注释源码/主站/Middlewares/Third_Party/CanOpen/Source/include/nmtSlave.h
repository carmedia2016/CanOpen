#ifndef __nmtSlave_h__
#define __nmtSlave_h__
#include <applicfg.h>
#include "data.h"

/* 处理主站控制从站状态改变报文 */
void proceedNMTstateChange (CO_Data* d, Message * m);

/* 从站发送引导报文 */
UNS8 slaveSendBootUp (CO_Data* d);

#endif
