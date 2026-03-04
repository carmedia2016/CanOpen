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

/* SDO报文读取成功回调函数 */
void SDOCallback_t_Index1800_Subindex0(CO_Data* d, UNS8 nodeId)
{
	UNS8 data;
	UNS32 size = 1;
	UNS32 abortCode;
	
	getReadResultNetworkDict(d, nodeId, &data, &size, &abortCode);
	
	printf("abortCode = %ld, size = %ld, data = %d\r\n", abortCode, size, data);
}

/* 主线程 */
void main_thread(void)
{
	uint8_t i = 0;
	
	/* 系统初始化函数 */
	user_system_frame_init();
	
	/* 节点初始化 */
	setState(&ObjDict_Data, Pre_operational);
	setState(&ObjDict_Data, Operational);
	
	while(1)
	{
		/* 刷新独立看门狗 */
		HAL_IWDG_Refresh(&hiwdg);		

		/* 每30秒使用一次SDO报文，获取从站索引0x1800子索引0x00中的数据 */
		if(i != 30){
			i++;
		}
		else{
			readNetworkDictCallback(&ObjDict_Data, 1, 0x1800, 0x00, int8, SDOCallback_t_Index1800_Subindex0, 0);
			i = 0;
		}
		
		HAL_GPIO_TogglePin(SYS_LED_GPIO_Port, SYS_LED_Pin);		
		HAL_Delay(1000);
	}
}
