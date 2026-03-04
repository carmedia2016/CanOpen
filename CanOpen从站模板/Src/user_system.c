#include "user_system.h"

/* 系统初始化函数 */
void user_system_frame_init(void)
{
	printf("\r\nCanOpen_Master_system_frame_init_V1 ... \r\n");	
	
	/* CAN初始化 */
	can_init();
	
	/* 开启定时器 */
	HAL_TIM_Base_Start_IT(&htim1);
  
	/* 独立开门狗开始 */
	HAL_IWDG_Start(&hiwdg);
	
	printf("CanOpen_Master_system_frame_init_V1 OK \r\n\r\n");
}

/* 主线程 */
void main_thread(void)
{
	/* 系统初始化函数 */
	user_system_frame_init();
	setNodeId(&ObjDict_Data, 0x01);
	setState(&ObjDict_Data, Initialisation);	
	while(1)
	{
		/* 刷新独立看门狗 */
		HAL_IWDG_Refresh(&hiwdg);		
		
		HAL_GPIO_TogglePin(SYS_LED_GPIO_Port, SYS_LED_Pin);
		
		HAL_Delay(1000);
	}
}
