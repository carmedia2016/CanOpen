#include "data.h"
#include "sync.h"
#include "canfestival.h"
#include "sysdep.h"

/* 同步定时事件回调函数 */
void SyncAlarm(CO_Data *d, UNS32 id);
/* 当0x1005(是否开启同步报文)、0x1006(同步报文发送周期)被改变时回调该函数，用于重新设置同步报文定时事件 */
UNS32 OnCOB_ID_SyncUpdate(CO_Data *d, const indextable *unsused_indextable, UNS8 unsused_bSubindex);

/* 同步定时事件回调函数 */
void SyncAlarm(CO_Data *d, UNS32 id)
{
	/* 发送同步报文 */
	sendSYNC(d);
}

/* 当0x1005(是否开启同步报文)、0x1006(同步报文发送周期)被改变时回调该函数，用于重新设置同步报文定时事件 */
UNS32 OnCOB_ID_SyncUpdate(CO_Data *d, const indextable *unsused_indextable, UNS8 unsused_bSubindex)
{
	/* 重启同步报文定时事件 */
	startSYNC(d);
	return 0;
}

/* 重启同步报文定时事件 */
void startSYNC(CO_Data* d)
{
	/* 如果同步报文已经启动，则先停止 */
	if(d->syncTimer != TIMER_NONE)
	{
		stopSYNC(d);
	}

	/* 注册0x1005和0x1006的回调函数为OnCOB_ID_SyncUpdate，一旦改变则用户可以调用很方便的OnCOB_ID_SyncUpdate */
	RegisterSetODentryCallBack(d, 0x1005, 0, &OnCOB_ID_SyncUpdate);
	RegisterSetODentryCallBack(d, 0x1006, 0, &OnCOB_ID_SyncUpdate);

	/* 如果在字典中配置了同步报文 */
	if(*d->COB_ID_Sync & 0x40000000ul && *d->Sync_Cycle_Period)
	{
		/* 设置同步定时事件回调函数 */
		d->syncTimer = SetAlarm(d, 0, &SyncAlarm, US_TO_TIMEVAL(*d->Sync_Cycle_Period), US_TO_TIMEVAL(*d->Sync_Cycle_Period));
	}
}

/* 停止同步报文 */ 
void stopSYNC(CO_Data *d)
{
	/* 将0x1005和0x1006的回调函数清除 */
	RegisterSetODentryCallBack(d, 0x1005, 0, NULL);
	RegisterSetODentryCallBack(d, 0x1006, 0, NULL);
	/* 删除同步报文定时事件回调函数 */
	d->syncTimer = DelAlarm(d->syncTimer);
}

/* 组装同步报文消息并发送 */
UNS8 sendSYNCMessage(CO_Data *d)
{
  Message m;
  
  MSG_WAR(0x3001, "sendSYNC ", 0);
  
  m.cob_id = (UNS16)UNS16_LE(*d->COB_ID_Sync);
  m.rtr = NOT_A_REQUEST;
  m.len = 0;
  
  return canSend(d->canHandle,&m);
}

/* 发送同步报文 */
UNS8 sendSYNC(CO_Data *d)
{
  UNS8 res;
	
	/* 组装同步报文消息并发送 */
  res = sendSYNCMessage(d);
	
	/* 处理同步报文 */
  proceedSYNC(d);
	
  return res;
}

/* 处理同步报文 */
UNS8 proceedSYNC(CO_Data *d)
{
  UNS8 res;
  
  MSG_WAR(0x3002, "SYNC received. Proceed. ", 0);
  
	/* 接收到同步报文钩子函数 */
  (*d->post_sync)(d);

  /* 判断当前状态是否允许PDO报文 */
  if(! d->CurrentCommunicationState.csPDO) 
    return 0;

	/* 当收到同步报文时，要进行处理并判定是否要发送一次PDO同步事件 */
  res = _sendPDOevent(d, 1);	/* 1表示为同步事件，0表示非同步事件 */
  
  /* 发送PDO钩子函数 */
  (*d->post_TPDO)(d);
  
  return res;
  
}

/* 接收到同步报文钩子函数 */
void _post_sync(CO_Data *d){}
/* 发送PDO钩子函数 */
void _post_TPDO(CO_Data *d){}
