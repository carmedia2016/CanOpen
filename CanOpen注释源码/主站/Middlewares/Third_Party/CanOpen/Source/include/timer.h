#ifndef __timer_h__
#define __timer_h__
#include <timerscfg.h>
#include <applicfg.h>

/* 定时事件句柄 */
#define TIMER_HANDLE INTEGER16

#include "data.h"

/* 定时事件入口状态 */
#define TIMER_FREE 0				/* 空闲 */
#define TIMER_ARMED 1				/* 被占用 */
#define TIMER_TRIG 2				/* 单次触发 */
#define TIMER_TRIG_PERIOD 3	/* 周期触发 */

#define TIMER_NONE -1				/* 错误返回 */

/* 定时事件回调函数函数指针 */
typedef void (*TimerCallback_t)(CO_Data* d, UNS32 id);

/* 定时事件入口结构体 */
struct struct_s_timer_entry 
{
	UNS8 state;								/* 定时事件入口状态 */
	CO_Data *d;								/* 字典指针 */
	TimerCallback_t callback; /* 回调函数 */
	UNS32 id;									/* 回调函数参数 */
	TIMEVAL val;							/* 定时事件 */
	TIMEVAL interval;					/* 是否周期触发，0表示单次触发，非0表示周期触发 */
};

typedef struct struct_s_timer_entry s_timer_entry;

/* 添加一个定时事件 */
TIMER_HANDLE SetAlarm(CO_Data* d, UNS32 id, TimerCallback_t callback, TIMEVAL value, TIMEVAL period);

/* 删除该定时事件 */
TIMER_HANDLE DelAlarm(TIMER_HANDLE handle);

/* 定时事件触发处理函数 */
void TimeDispatch(void);

/* 设置定时器自动重载值 */
void setTimer(TIMEVAL value);

/* 获取当前定时器计数器值 */
TIMEVAL getElapsedTime(void);

#endif
