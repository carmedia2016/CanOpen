#ifndef __pdo_h__
#define __pdo_h__
#include <applicfg.h>
#include <def.h>
#include "canopen.h"

typedef struct struct_s_PDO_status s_PDO_status;

#include "data.h"

/* 接收超时回调函数 */
void _RxPDO_EventTimers_Handler(CO_Data *d, UNS32 pdoNum);

/* PDO通道状态 */
#define PDO_INHIBITED 0x01			/* 禁止 */
#define PDO_RTR_SYNC_READY 0x01	/* 就绪 */

/* PDO通道结构体 */
struct struct_s_PDO_status 
{
  UNS8 transmit_type_parameter;	/* 通道状态 同步周期数/禁止/就绪 */
  TIMER_HANDLE event_timer;			/* 事件定时事件句柄 */
  TIMER_HANDLE inhibit_timer;		/* 禁止定时事件句柄 */
  Message last_message;
};

/* PDO通道状态初始化 */
#define s_PDO_status_Initializer {0, TIMER_NONE, TIMER_NONE, Message_Initializer}

/* PDO类型 */
#define TRANS_EVERY_N_SYNC(n) (n)		/* 同步周期 */
#define TRANS_SYNC_ACYCLIC    0   	/* 同步非周期 */
#define TRANS_SYNC_MIN        1   	/* 最小同步周期数 */
#define TRANS_SYNC_MAX        240 	/* 最大同步周期数 */
#define TRANS_RTR_SYNC        252 	/* 同步远程请求(有消息准备好就发准备好的，没有构建一个) */
#define TRANS_RTR             253 	/* 异步远程请求 */
#define TRANS_EVENT_SPECIFIC  254		/* 制造商特定事件 */
#define TRANS_EVENT_PROFILE   255		/* 设备子协议特定事件 */

/* 构建PDO数据包 */
UNS8 buildPDO(CO_Data* d, UNS8 numPdo, Message *pdo);

/* 主站发送一个PDO远程请求 */
UNS8 sendPDOrequest( CO_Data* d, UNS16 RPDOIndex );

/* PDO报文处理函数 */
UNS8 proceedPDO (CO_Data* d, Message *m);

/* 事件触发发送PDO */
UNS8 sendPDOevent (CO_Data* d);
UNS8 sendOnePDOevent (CO_Data* d, UNS8 pdoNum);

/* 检查事件类型，判断是否需要发送PDO报文 */
UNS8 _sendPDOevent(CO_Data* d, UNS8 isSyncEvent);

/* PDO初始化 */
void PDOInit(CO_Data* d);

/* PDO停止 */
void PDOStop(CO_Data* d);

/* PDO事件定时器回调函数 */
void PDOEventTimerAlarm(CO_Data* d, UNS32 pdoNum);

/* PDO禁止时间回调函数 */
void PDOInhibitTimerAlarm(CO_Data* d, UNS32 pdoNum);

/* 将数据从源地址拷贝到目标地址 */
void CopyBits(UNS8 NbBits, UNS8* SrcByteIndex, UNS8 SrcBitIndex, UNS8 SrcBigEndian, UNS8* DestByteIndex, UNS8 DestBitIndex, UNS8 DestBigEndian);

#endif
