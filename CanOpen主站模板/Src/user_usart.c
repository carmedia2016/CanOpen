#include "user_usart.h"

/* 串口重定向 */
int fputc(int ch, FILE *f)
{
	while(HAL_UART_GetState(&huart1) == HAL_UART_STATE_BUSY_TX){}
	HAL_UART_Transmit(&huart1, (uint8_t *)&ch, 1, 100);
  return ch;
}
