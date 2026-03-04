#ifndef __emcy_h__
#define __emcy_h__
#include <applicfg.h>

/* 错误状态 */
typedef enum enum_errorState 
{
  Error_free			= 0x00, 	/* 当前无错误 */
  Error_occurred	= 0x01		/* 当前有错误 */
}e_errorState;

/* 错误记录结构体 */
typedef struct 
{
	UNS16 errCode;
	UNS8 errRegMask;
	UNS8 active;
}s_errors;

#include "data.h"

typedef void (*post_emcy_t)(CO_Data* d, UNS8 nodeID, UNS16 errCode, UNS8 errReg);
void _post_emcy(CO_Data* d, UNS8 nodeID, UNS16 errCode, UNS8 errReg);

/* 记录一个错误 */
UNS8 EMCY_setError(CO_Data* d, UNS16 errCode, UNS8 errRegMask, UNS16 addInfo);

/* 清除一个错误 */
void EMCY_errorRecovered(CO_Data* d, UNS16 errCode);

/* 紧急报文初始化 */
void emergencyInit(CO_Data* d);

/* 紧急报文停止 */
void emergencyStop(CO_Data* d);

/* 处理紧急报文 */
void proceedEMCY(CO_Data* d, Message* m);

#endif
