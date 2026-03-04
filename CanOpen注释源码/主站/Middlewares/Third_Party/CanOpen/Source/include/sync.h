#ifndef __SYNC_h__
#define __SYNC_h__

/* 重启同步报文定时事件 */
void startSYNC(CO_Data *d);

/* 停止同步报文 */ 
void stopSYNC(CO_Data *d);

/* 接收到同步报文钩子函数 */
typedef void(*post_sync_t)(CO_Data *);
void _post_sync(CO_Data *d);

/* 发送PDO钩子函数 */
typedef void(*post_TPDO_t)(CO_Data *);
void _post_TPDO(CO_Data *d);

/* 发送同步报文 */
UNS8 sendSYNC(CO_Data *d);

/* 组装同步报文消息并发送 */
UNS8 sendSYNCMessage(CO_Data *d);

/* 处理同步报文 */
UNS8 proceedSYNC(CO_Data *d);

#endif
