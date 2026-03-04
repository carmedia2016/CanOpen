#ifndef __USER_CAN_H_
#define __USER_CAN_H_
#include "user_system.h"

/* CAN总线初始化 */
void can_init(void);
/* CAN过滤器配置 */
void can_filter_config(void);
/* CAN发送数据函数 */
uint8_t canSend(CAN_PORT notused, Message *TxMessage);

#endif
