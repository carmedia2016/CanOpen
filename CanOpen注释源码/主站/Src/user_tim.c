#include "user_tim.h"

/* 最仅一次中断触发时的计数值 */
static TIMEVAL last_time_set = 0;

/* 功能：设置定时器在value微妙之后触发 */
void setTimer(TIMEVAL value)
{
	uint16_t capture = 0;

	capture = htim1.Instance->CNT;					/* 计数器值 */
	htim1.Instance->ARR = capture + value;	/* 自动重载寄存器值 */
}

/* 获取定时器当前计数值 */
TIMEVAL getElapsedTime(void)
{
	uint16_t timer = htim1.Instance->CNT;	/* 计数器值 */
	timer = timer - last_time_set;
	return timer;
}

/* 定时器回调函数 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
	switch((uint32_t)htim->Instance)
	{
		case (uint32_t)TIM1:
			last_time_set = htim1.Instance->CNT;
			TimeDispatch();
			break;
		
		default:
			break;
	}
}
