#ifndef __USER_TIM_H_
#define __USER_TIM_H_
#include "user_system.h"

/* 功能：设置定时器在value微妙之后触发 */
void setTimer(TIMEVAL value);
/* 获取定时器当前计数值 */
TIMEVAL getElapsedTime(void);

#endif
