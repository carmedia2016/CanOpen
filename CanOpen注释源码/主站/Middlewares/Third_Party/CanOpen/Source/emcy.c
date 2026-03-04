#include <data.h>
#include "emcy.h"
#include "canfestival.h"
#include "sysdep.h"

UNS32 OnNumberOfErrorsUpdate(CO_Data *d, const indextable *unsused_indextable, UNS8 unsused_bSubindex);

#define Data data

/* 当0x1003被改变时回调该函数，用于将所有错误记录清空 */
UNS32 OnNumberOfErrorsUpdate(CO_Data* d, const indextable * unsused_indextable, UNS8 unsused_bSubindex)
{
	UNS8 index;

	/* 如果错误数为0的话，清除所有错误记录 */
	if(*d->error_number == 0)
	{
		for(index = 0; index < d->error_history_size; ++index)
			*(d->error_first_element + index) = 0;
	}
	else
		;
	
  return 0;
}

/* 紧急报文初始化 */
void emergencyInit(CO_Data *d)
{
	/* 注册0x1003的回调函数为OnNumberOfErrorsUpdate，一旦改变则用户可以很方便地调用OnNumberOfErrorsUpdate */
  RegisterSetODentryCallBack(d, 0x1003, 0x00, &OnNumberOfErrorsUpdate);

	/* 错误数重置为0 */
  *d->error_number = 0;
}

/* 紧急报文停止 */
void emergencyStop(CO_Data* d)
{
  
}

/* 构建并发送紧急报文 */
UNS8 sendEMCY(CO_Data* d, UNS16 errCode, UNS8 errRegister, const void *Specific, UNS8 SpecificLength)
{
	Message m;
  
	MSG_WAR(0x3051, "sendEMCY", 0);
  
	m.cob_id = (UNS16)(*(UNS32 *)d->error_cobid);
	m.rtr = NOT_A_REQUEST;	
	m.Data[0] = errCode & 0xFF;
	m.Data[1] = (errCode >> 8) & 0xFF;
	m.Data[2] = errRegister;

	if(Specific==NULL)
	{
	  m.Data[3] = 0;
	  m.Data[4] = 0;
	  m.Data[5] = 0;
	  m.Data[6] = 0;
	  m.Data[7] = 0;
	  SpecificLength = 5;
	}
	else
	{
    if(SpecificLength > 5) 
		{
			SpecificLength = 5;
		}
		
		memcpy(&m.Data[3], Specific, SpecificLength);	  
	}
	m.len = SpecificLength + 3;
  
	return canSend(d->canHandle,&m);
}

/* 记录一个错误 */
UNS8 EMCY_setError(CO_Data *d, UNS16 errCode, UNS8 errRegMask, UNS16 addInfo)
{
	UNS8 index;
	UNS8 errRegister_tmp;
	
	/* 遍历所有错误记录 */
	for(index = 0; index < EMCY_MAX_ERRORS; ++index)
	{
		/* 如果记录过该错误 */
		if(d->error_data[index].errCode == errCode)
		{
			/* 该错误依然存在，尚未解决，则不再记录 */
			if(d->error_data[index].active)
			{
				MSG_WAR(0x3052, "EMCY message already sent", 0);
				return 0;
			}
			/* 该错误记录过，但已经解决，则重新置为未解决 */
			else 
				d->error_data[index].active = 1;
			break;
		}
	}
	
	/* 如果没记录过该错误，则找一个空位，把该错误放进去 */
	if(index == EMCY_MAX_ERRORS)
	{
		for(index = 0; index < EMCY_MAX_ERRORS; ++index) 
		{
			if(d->error_data[index].active == 0) 
				break;
		}
	}
	
	/* 如果错误已经没有位置存放了，就直接退出 */
	if(index == EMCY_MAX_ERRORS)
	{
		MSG_ERR(0x3053, "error_data full", 0);
		return 1;
	}
	
	/* 记录该错误 */
	d->error_data[index].errCode = errCode;
	d->error_data[index].errRegMask = errRegMask;
	d->error_data[index].active = 1;
	
	/* 把错误状态置为目前有错误出现 */
	d->error_state = Error_occurred;

	/* 每个错误事先约定好位数，组成一个错误码 */
	for(index = 0, errRegister_tmp = 0; index < EMCY_MAX_ERRORS; ++index)
	{
		if(d->error_data[index].active == 1)
		{
			errRegister_tmp |= d->error_data[index].errRegMask;
		}
	}
	
	/* 把错误码存起来 */
	*d->error_register = errRegister_tmp;
	
	/* 把错误码和错误信息做成日志，并且按照时间排列，最近的放在前面，最早的放在后面 */
	/* 重置的时候，可以将该日志清空 */
	for(index = d->error_history_size - 1; index > 0; --index)
	{
		*(d->error_first_element + index) = *(d->error_first_element + index - 1);
	}
	*(d->error_first_element) = errCode | ((UNS32)addInfo << 16);
	
	/* 更新错误总数 */
	if(*d->error_number < d->error_history_size) 
	{
		++(*d->error_number);
	}
	
	/* 如果当前允许传输紧急报文，则上报该错误 */
	if(d->CurrentCommunicationState.csEmergency)
	{
		return sendEMCY(d, errCode, *d->error_register, NULL, 0);
	}
	else 
		return 1;
}

/* 清除一个错误 */
void EMCY_errorRecovered(CO_Data *d, UNS16 errCode)
{
	UNS8 index;
	UNS8 errRegister_tmp;
	UNS8 anyActiveError = 0;
	
	/* 找出该错误存放位置 */
	for(index = 0; index < EMCY_MAX_ERRORS; ++index)
	{
		if(d->error_data[index].errCode == errCode)
		{
			break;
		}
	}
	
	/* 如果找到，并且该错误未被解决 */
	if((index != EMCY_MAX_ERRORS) && (d->error_data[index].active == 1))
	{
		/* 将该错误记录置为已经解决 */
		d->error_data[index].active = 0;
		
		/* 遍历所有错误记录，每个错误事先约定好位数，组成一个错误码 */
		for(index = 0, errRegister_tmp = 0; index < EMCY_MAX_ERRORS; ++index)
		{
			if(d->error_data[index].active == 1)
			{
				anyActiveError = 1;
				errRegister_tmp |= d->error_data[index].errRegMask;
			}
		}
		
		/* 如果已经没有错误存在，则把错误状态置为无错误，并上报主站 */
		if(anyActiveError == 0)
		{
			d->error_state = Error_free;
			/* 如果在当前状态下允许紧急报文的话 */
			if(d->CurrentCommunicationState.csEmergency)
				sendEMCY(d, 0x0000, 0x00, NULL, 0);
		}
		/* 更新错误码 */
		*d->error_register = errRegister_tmp;
	}
	else
		MSG_WAR(0x3054, "recovered error was not active", 0);
}

/* 处理紧急报文 */
void proceedEMCY(CO_Data* d, Message* m)
{
	UNS8 nodeID;
	UNS16 errCode;
	UNS8 errReg;
	
	MSG_WAR(0x3055, "EMCY received. Proceed. ", 0);
  
	/* 紧急报文固定8字节 */
	if(m->len != 8) 
	{
		MSG_ERR(0x1056, "Error size EMCY. CobId  : ", m->cob_id);
		return;
	}
	
	/* 取出节点ID */
	nodeID = m->cob_id & 0x7F;
	/* 取出错误信息 */
	errCode = m->Data[0] | ((UNS16)m->Data[1] << 8);
	errReg = m->Data[2];
	
	/* 调用钩子函数 */
	(*d->post_emcy)(d, nodeID, errCode, errReg);
}

void _post_emcy(CO_Data* d, UNS8 nodeID, UNS16 errCode, UNS8 errReg){}
