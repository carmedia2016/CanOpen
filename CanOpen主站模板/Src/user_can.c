#include "user_can.h"

CanTxMsgTypeDef TxMessage;	/* CAN发送邮箱 */
CanRxMsgTypeDef RxMessage;	/* CAN接收邮箱 */

/* CAN总线初始化 */
void can_init(void)
{
	hcan.pTxMsg = &TxMessage;
  hcan.pRxMsg = &RxMessage;

	/* CAN过滤器配置 */
	can_filter_config();

	/* CAN接收中断使能 */
	HAL_CAN_Receive_IT(&hcan, CAN_FIFO0);

	printf("can_init OK\r\n");
}

/* CAN过滤器配置 */
void can_filter_config(void)
{
	CAN_FilterConfTypeDef sFilterConfig;

	/* 配置过滤器0组，配置成只要是标准ID都接受 */
  sFilterConfig.FilterNumber = 0;
  sFilterConfig.FilterMode = CAN_FILTERMODE_IDMASK;	/* 屏蔽模式 */
  sFilterConfig.FilterScale = CAN_FILTERSCALE_32BIT;	/* 32位模式 */
  sFilterConfig.FilterIdHigh = (0x00 << 3 & 0xFFFF0000) >> 16;	/* ID为0x00 */
  sFilterConfig.FilterIdLow =  (0x00 << 3 & 0xFFFF) | CAN_ID_STD | CAN_RTR_DATA;	/* ID为0x00，标准ID，数据帧 */
  sFilterConfig.FilterMaskIdHigh = 0x0000;
  sFilterConfig.FilterMaskIdLow = 0x0004;	/* 只要是标准ID都接受 */
  sFilterConfig.FilterFIFOAssignment = 0;
  sFilterConfig.FilterActivation = ENABLE;
  sFilterConfig.BankNumber = 14;
  HAL_CAN_ConfigFilter(&hcan, &sFilterConfig);
}

/* CAN1接收中断回调 */
void HAL_CAN_RxCpltCallback(CAN_HandleTypeDef *hcan)
{
	Message Rx_Message;

	/* 初始化接收消息 */
	Rx_Message.cob_id = hcan->pRxMsg->StdId;
	Rx_Message.rtr = hcan->pRxMsg->RTR == CAN_RTR_DATA ? 0 : 1;
	Rx_Message.len = hcan->pRxMsg->DLC;
	memcpy(Rx_Message.data, hcan->pRxMsg->Data, hcan->pRxMsg->DLC);	
	
	printf("rx...\r\nfunction[%x] nodeId[%d] rtr[%s] len[%d]\r\n", Rx_Message.cob_id >> 7, Rx_Message.cob_id & 0x7F, 
					Rx_Message.rtr == CAN_RTR_DATA ? "data" : "remote", Rx_Message.len);
	for(uint8_t i = 0; i < Rx_Message.len; i++)
		printf("data_%d[%d] ", i, Rx_Message.data[i]);
	printf("\r\n");
	
	/* 分类处理报文 */
	canDispatch(&ObjDict_Data, &Rx_Message);

	/* CAN1 中断接收使能 */
	if(HAL_CAN_Receive_IT(hcan, CAN_FIFO0) != HAL_OK)
	{
		printf("HAL_CAN_RxCpltCallback() HAL_CAN_Receive_IT() HAL_ERROR\r\n");
		hcan->Instance->IER |= 1<<1;
	}
}

/* CAN发送数据函数 */
uint8_t canSend(CAN_PORT notused, Message *TxMessage)
{
	uint8_t i;

	printf("tx...\r\nfunction[%x] nodeId[%d] rtr[%s] len[%d]\r\n", TxMessage->cob_id >> 7, TxMessage->cob_id & 0x7F, 
					TxMessage->rtr == CAN_RTR_DATA ? "data" : "remote", TxMessage->len);
	for(uint8_t i = 0; i < TxMessage->len; i++)
		printf("data_%d[%d] ", i, TxMessage->data[i]);
	printf("\r\n");
	
	/* 组装CAN数据包 */
	hcan.pTxMsg->DLC = TxMessage->len;														/* 数据长度 */
	memcpy(hcan.pTxMsg->Data, TxMessage->data, TxMessage->len);		/* 数据 */
	hcan.pTxMsg->IDE = CAN_ID_STD;																/* 标准ID */
	hcan.pTxMsg->StdId = TxMessage->cob_id;												/* 标识符 */
	hcan.pTxMsg->RTR = TxMessage->rtr == CAN_RTR_DATA ? 0 : 2;		/* 数据帧 */
	
	/* 发送数据 */
	while(HAL_CAN_GetState(&hcan) == HAL_CAN_STATE_BUSY_TX_RX){}
	for(i = 0; HAL_CAN_Transmit(&hcan,100)!= HAL_OK && i < 3; i++){}
	if(i >= 3) printf("%s %d control CAN1_SEND ERROR\r\n",__FILE__, __LINE__);

	return i != 3 ? 0 : 1; 
}
