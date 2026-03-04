#include <applicfg.h>
#include "timer.h"

/* 定时事件入口，MAX_NB_TIMER表示最多可以创建的事件数 */
s_timer_entry timers[MAX_NB_TIMER] = {{TIMER_FREE, NULL, NULL, 0, 0, 0},};

/* 定时器休眠时间 */
TIMEVAL total_sleep_time = TIMEVAL_MAX;
/* 当前已添加事件数 */
TIMER_HANDLE last_timer_raw = -1;

/* 计算ab最小值 */
#define min_val(a, b) ((a < b) ? a : b)

/* 功能：添加一个定时事件
 * 参数：d表示字典指针
 *			 id作为回调函数的参数，用以区分事件
 *			 callback是回调函数
 *			 value表示定时时间(32位即最长71.6分钟)
 *			 period为0表示单次触发，不为0表示循环触发
*/
TIMER_HANDLE SetAlarm(CO_Data *d, UNS32 id, TimerCallback_t callback, TIMEVAL value, TIMEVAL period)
{
	TIMER_HANDLE row_number;
	s_timer_entry *row;

	/* 遍历定时事件入口，查看所有入口是否有空闲，如果有则添加该事件 */
	for(row_number = 0, row = timers; row_number <= last_timer_raw + 1 && row_number < MAX_NB_TIMER; row_number++, row++)
	{
		/* 找到空闲入口 */
		if(callback && row->state == TIMER_FREE)
		{
			TIMEVAL real_timer_value;
			TIMEVAL elapsed_time;

			/* 更新已添加的事件数 */
			if (row_number == last_timer_raw + 1) 
				last_timer_raw++;

			/* 获取定时器当前计数值 */
			elapsed_time = getElapsedTime();
			/* STM32自动重载寄存器为16位，所以这个触发值不能大于65535 */
			real_timer_value = value;
			real_timer_value = min_val(real_timer_value, TIMEVAL_MAX);
			
			/* 比较原本预定下一次触发时间和本事件触发时间，如果本事件先触发，则更新一下定时器自动重载值 */
			if(total_sleep_time > elapsed_time && total_sleep_time - elapsed_time > real_timer_value)
			{
				/* 更新休眠时间，即下一次触发时的计数器值 */
				total_sleep_time = elapsed_time + real_timer_value;
				/* 设置自动重载值 */
				setTimer(real_timer_value);
			}
			
			/* 将该事件添加进入口 */
			row->callback = callback;
			row->d = d;
			row->id = id;
			row->val = value + elapsed_time;
			row->interval = period;
			row->state = TIMER_ARMED;
			
			/* 返回该事件入口下标，作为定时事件句柄 */
			return row_number;
		}
	}

	/* 没有空闲入口，返回错误-1 */
	return TIMER_NONE;
}

/* 删除该定时事件 */
TIMER_HANDLE DelAlarm(TIMER_HANDLE handle)
{
	MSG_WAR(0x3320, "DelAlarm. handle = ", handle);
	
	/* 检查一下该句柄 */
	if(handle != TIMER_NONE)
	{
		/* 更新已添加的事件数 */
		if(handle == last_timer_raw)
			last_timer_raw--;
		
		/* 将该定时事件入口设为空闲状态 */
		timers[handle].state = TIMER_FREE;
	}
	
	return TIMER_NONE;
}

/* 定时事件触发处理函数 */
void TimeDispatch(void)
{
	TIMER_HANDLE i;
	TIMEVAL next_wakeup = TIMEVAL_MAX;
	/* 记录一下从定时器触发到运行到这里所用时间，用于校准 */
	UNS32 overrun = (UNS32)getElapsedTime();
	/* 校准总共休眠了多少时间 */
	TIMEVAL real_total_sleep_time = total_sleep_time + overrun;
	s_timer_entry *row;

	/* 遍历所有时间入口，如果需要触发则调用回调函数，如果不需要触发则更新触发时间 */
	for(i=0, row = timers; i <= last_timer_raw; i++, row++)
	{
		/* 判断一下该定时间入口是否被占用 */
		if(row->state & TIMER_ARMED)
		{
			/* 判断一下是否需要触发 */
			/* 需要触发 */
			if(row->val <= real_total_sleep_time)
			{
				/* 查看是否为周期触发 */
				/* 单次触发 */
				if(!row->interval)
				{
					/* 状态计为已单次触发 */
					row->state = TIMER_TRIG;
				}
				/* 周期触发 */
				else
				{
					/* 校正定时时间 */
					row->val = row->interval - (overrun % (UNS32)row->interval);
					/* 状态置为已周期触发 */
					row->state = TIMER_TRIG_PERIOD;
					
					/* 和最近触发时间比较，并记录两者间更小的触发时间 */
					if(row->val < next_wakeup)
						next_wakeup = row->val;
				}
			}
			/* 不需要触发 */
			else
			{
				/* 更新一下触发时间 */
				row->val -= real_total_sleep_time;

				/* 和最近触发时间比较，并记录两者间更小的触发时间 */
				if(row->val < next_wakeup)
					next_wakeup = row->val;
			}
		}
	}

	/* 更新休眠时间，即下一次触发时的计数器值 */
	total_sleep_time = next_wakeup;

	/* 设置自动重载值 */
	setTimer(next_wakeup);

	/* 更新一下定时事件入口状态，单次触发的更新为空闲，周期触发的更新为被占用 */
	for(i=0, row = timers; i<=last_timer_raw; i++, row++)
	{
		/* 判断是否被单次触发或者周期触发 */
		if(row->state & TIMER_TRIG)
		{
			/* 将单次触发更新为空闲，周期触发的更新为被占用 */
			row->state &= ~TIMER_TRIG;
			
			/* 需要触发的事件，调用一下回调函数 */
			if(row->callback)
				(*row->callback)(row->d, row->id);
		}
	}
}
