#include <stdlib.h>
#include "canfestival.h"
#include "sysdep.h"

#define NO_INLINE

#ifdef NO_INLINE
	#define INLINE
#else
	#define INLINE inline
#endif

UNS8 GetSDOClientFromNodeId(CO_Data* d, UNS8 nodeId);

INLINE UNS8 _writeNetworkDict(CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, SDOCallback_t Callback, UNS8 endianize, UNS8 useBlockMode);

INLINE UNS8 _readNetworkDict (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, SDOCallback_t Callback, UNS8 useBlockMode);

/* 获取SDO报文首字节的高3位，即SDO报文类型 */
#define getSDOcs(byte) (byte >> 5)

/* 获取SDO报文首字节的bit2-3位，即SDO报文无意义字节数 */
#define getSDOn2(byte) ((byte >> 2) & 3)

#define getSDOn3(byte) ((byte >> 1) & 7)

/* 获取SDO报文首字节的bit1，即e 0表示正常传送 1表示加速传送 */
#define getSDOe(byte) ((byte >> 1) & 1)

/* 获取SDO报文首字节的bit0，即s 0表示数据长度未指明 1表示数据长度指明 */
#define getSDOs(byte) (byte & 1)

/* 获取SDO报文首字节的bit0，即c 0表示有后续分段 1表示最后一个分段 */
#define getSDOc(byte) (byte & 1)

#define getSDOt(byte) ((byte >> 4) & 1)

/* 获取启动域下载SDO报文第二到第三个字节，即索引 */
#define getSDOindex(byte1, byte2) (((UNS16)byte2 << 8) | ((UNS16)byte1))

/* 获取启动域下载SDO报文第四个字节，即子索引 */
#define getSDOsubIndex(byte3) (byte3)

#define getSDOblockSC(byte) (byte & 3)

/* SDO超时回调函数 */
void SDOTimeoutAlarm(CO_Data *d, UNS32 id)
{
	UNS16 offset;
	UNS8 nodeId;

	/* 先检查该SDO客户端在不在正确的范围内 */
	offset = d->firstIndex->SDO_CLT;
	if((offset == 0) || ((offset + d->transfers[id].CliServNbr) > d->lastIndex->SDO_CLT)) 
	{
		return;
	}
	
	/* 服务器节点ID*/
	nodeId = (UNS8)*((UNS32*)d->objdict[offset + d->transfers[id].CliServNbr].pSubindex[3].pObject);
	
	MSG_ERR(0x1A01, "SDO timeout. SDO response not received.", 0);
	MSG_WAR(0x2A02, "server node id : ", nodeId);
	MSG_WAR(0x2A02, "         index : ", d->transfers[id].index);
	MSG_WAR(0x2A02, "      subIndex : ", d->transfers[id].subIndex);

	/* 发送中止报文，并将传输通道设为中止状态 */
	d->transfers[id].timer = TIMER_NONE;
	d->transfers[id].state = SDO_ABORTED_INTERNAL;
	sendSDOabort(d, d->transfers[id].whoami, d->transfers[id].CliServNbr, d->transfers[id].index, d->transfers[id].subIndex, SDOABT_TIMED_OUT);
	d->transfers[id].abortCode = SDOABT_TIMED_OUT;
	
	/* 超时回调函数 */
	if(d->transfers[id].Callback)
		(*d->transfers[id].Callback)(d, nodeId);

	/* 复位该SDO传输通道 */
	if(d->transfers[id].abortCode == SDOABT_TIMED_OUT) 
		resetSDOline(d, (UNS8)id);
}

#define StopSDO_TIMER(id) \
	MSG_WAR(0x3A05, "StopSDO_TIMER for line : ", line);\
d->transfers[id].timer = DelAlarm(d->transfers[id].timer);

#define StartSDO_TIMER(id) \
	MSG_WAR(0x3A06, "StartSDO_TIMER for line : ", line);\
d->transfers[id].timer = SetAlarm(d,id,&SDOTimeoutAlarm,MS_TO_TIMEVAL(SDO_TIMEOUT_MS),0);

#define RestartSDO_TIMER(id) \
	MSG_WAR(0x3A07, "restartSDO_TIMER for line : ", line);\
if(d->transfers[id].timer != TIMER_NONE) { StopSDO_TIMER(id) StartSDO_TIMER(id) }

/* 复位该SDO传输通道 */
void resetSDO(CO_Data *d)
{
	UNS8 j;

	for(j = 0; j < SDO_MAX_SIMULTANEOUS_TRANSFERS; j++)
	{
		resetSDOline(d, j);
	}
}

/* 将数据从SDO传输通道缓冲区中存储到字典中 */
UNS32 SDOlineToObjdict(CO_Data *d, UNS8 line)
{
	UNS32 size;
	UNS32 errorCode;
	
	MSG_WAR(0x3A08, "Enter in SDOlineToObjdict ", line);
	
	/* 如果SDO报文没指定长度，则接收多少放多少 */
	if(d->transfers[line].count == 0)
	{
		d->transfers[line].count = d->transfers[line].offset;
	}
	size = d->transfers[line].count;

#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	if(size > SDO_MAX_LENGTH_TRANSFER)
	{
		errorCode = setODentry(d, d->transfers[line].index, d->transfers[line].subIndex, (void *)d->transfers[line].dynamicData, &size, 1);
	}
	else
	{
		errorCode = setODentry(d, d->transfers[line].index, d->transfers[line].subIndex, (void *) d->transfers[line].data, &size, 1);
	}
#else
	/* 将数据存到字典中去 */
	errorCode = setODentry(d, d->transfers[line].index, d->transfers[line].subIndex, (void *) d->transfers[line].data, &size, 1);
#endif

	if(errorCode != OD_SUCCESSFUL)
		return errorCode;
	
	MSG_WAR(0x3A08, "exit of SDOlineToObjdict ", line);
	return 0;
}

/* 将字典中的数据放到SDO传输通道数据缓冲区中 */
UNS32 objdictToSDOline(CO_Data *d, UNS8 line)
{
	UNS32 size = SDO_MAX_LENGTH_TRANSFER;
	UNS8 dataType;
	UNS32 errorCode;

	MSG_WAR(0x3A05, "objdict->line index : ", d->transfers[line].index);
	MSG_WAR(0x3A06, "  subIndex : ", d->transfers[line].subIndex);

#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	errorCode = getODentry(d, d->transfers[line].index, d->transfers[line].subIndex, (void *)d->transfers[line].data, &size, &dataType, 1);
	if(errorCode == SDOABT_OUT_OF_MEMORY) 
	{
		if(size <= SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE) 
		{
			d->transfers[line].dynamicData = (UNS8 *) malloc(size * sizeof(UNS8));
			if(d->transfers[line].dynamicData != NULL) 
			{
				d->transfers[line].dynamicDataSize = size;
				errorCode = getODentry(d, d->transfers[line].index, d->transfers[line].subIndex, (void *)d->transfers[line].dynamicData, &d->transfers[line].dynamicDataSize, &dataType, 1);
			}
		}
	}
#else
	errorCode = getODentry(d, d->transfers[line].index, d->transfers[line].subIndex, (void *)d->transfers[line].data, &size, &dataType, 1);
#endif
	
	if(errorCode != OD_SUCCESSFUL)
		return errorCode;

	d->transfers[line].count = size;
	d->transfers[line].offset = 0;

	return 0;
}

/* SDO传输通道的缓冲区中的数据存到data中 */
UNS8 lineToSDO(CO_Data *d, UNS8 line, UNS32 nbBytes, UNS8 *data) 
{
	UNS8 i;
	UNS32 offset;

#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
	if((d->transfers[line].offset + nbBytes) > SDO_MAX_LENGTH_TRANSFER) 
	{
		MSG_ERR(0x1A10,"SDO Size of data too large. Exceed SDO_MAX_LENGTH_TRANSFER", nbBytes);
		return 0xFF;
	}
#endif
	/* 判断想要存进来的字节数是否大于预设值 */
	if((d->transfers[line].offset + nbBytes) > d->transfers[line].count) 
	{
		MSG_ERR(0x1A11,"SDO Size of data too large. Exceed count", nbBytes);
		return 0xFF;
	}
	
	/* 传输通道缓冲区已经存储字节的偏移量 */
	offset = d->transfers[line].offset;
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	if(d->transfers[line].count <= SDO_MAX_LENGTH_TRANSFER)
	{
		for(i = 0; i < nbBytes; i++)
		{
			*(data + i) = d->transfers[line].data[offset + i];
		}
	}
	else
	{
		if(d->transfers[line].dynamicData == NULL)
		{
			MSG_ERR(0x1A11,"SDO's dynamic buffer not allocated. Line", line);
			return 0xFF;
		}
		for(i = 0; i < nbBytes; i++)
			*(data + i) = d->transfers[line].dynamicData[offset + i];
	}
#else
	/* 将数据拷贝到传输通道缓冲区中 */
	for(i = 0; i < nbBytes; i++)
	{
		*(data + i) = d->transfers[line].data[offset + i];
	}
#endif
	/* 更新一下已经存储字节的偏移量 */
	d->transfers[line].offset = d->transfers[line].offset + nbBytes;
	return 0;
}

/* 将data中的数据存储到SDO通道数据缓冲区中 */
UNS8 SDOtoLine(CO_Data *d, UNS8 line, UNS32 nbBytes, UNS8 *data)
{
	UNS8 i;
	UNS32 offset;
#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
	if((d->transfers[line].offset + nbBytes) > SDO_MAX_LENGTH_TRANSFER) 
	{
		MSG_ERR(0x1A15,"SDO Size of data too large. Exceed SDO_MAX_LENGTH_TRANSFER", nbBytes);
		return 0xFF;
	}
#endif
	offset = d->transfers[line].offset;
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	{
		UNS8* lineData = d->transfers[line].data;
		if ((d->transfers[line].offset + nbBytes) > SDO_MAX_LENGTH_TRANSFER) {
			if (d->transfers[line].dynamicData == NULL) {
				d->transfers[line].dynamicData = (UNS8*) malloc(SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE);
				d->transfers[line].dynamicDataSize = SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE;

				if (d->transfers[line].dynamicData == NULL) {
					MSG_ERR(0x1A15,"SDO allocating dynamic buffer failed, size", SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE);
					return 0xFF;
				}
				memcpy(d->transfers[line].dynamicData, d->transfers[line].data, offset);
			}
			else if ((d->transfers[line].offset + nbBytes) > d->transfers[line].dynamicDataSize)
			{
				UNS8* newDynamicBuffer = (UNS8*) realloc(d->transfers[line].dynamicData, d->transfers[line].dynamicDataSize + SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE);
				if (newDynamicBuffer == NULL) {
					MSG_ERR(0x1A15,"SDO reallocating dynamic buffer failed, size", d->transfers[line].dynamicDataSize + SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE);
					return 0xFF;
				}
				d->transfers[line].dynamicData = newDynamicBuffer;
				d->transfers[line].dynamicDataSize += SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE;
			}
			lineData = d->transfers[line].dynamicData;
		}

		for (i = 0 ; i < nbBytes ; i++)
			lineData[offset + i] = * (data + i);
	}
#else
	for (i = 0 ; i < nbBytes ; i++)
		d->transfers[line].data[offset + i] = *(data + i);
#endif

	d->transfers[line].offset = d->transfers[line].offset + nbBytes;
	return 0;
}

/* SDO传输通道发生错误 */
UNS8 failedSDO(CO_Data *d, UNS8 CliServNbr, UNS8 whoami, UNS16 index, UNS8 subIndex, UNS32 abortCode)
{
	UNS8 err;
	UNS8 line;
	
	/* 获取该服务器/客户端正在使用的传输通道 */
	err = getSDOlineOnUse(d, CliServNbr, whoami, &line);
	/* 找了传输通道 */
	if(!err)
	{
		MSG_WAR(0x3A20, "FailedSDO : line found : ", line);
	}
	/* 作为服务器，没找到传输通道 */
	if((!err) && (whoami == SDO_SERVER)) 
	{
		/* 复位该SDO传输通道 */
		resetSDOline(d, line);
		MSG_WAR(0x3A21, "FailedSDO : line released : ", line);
	}
	/* 作为客户端，没找到传输通道 */
	if((!err) && (whoami == SDO_CLIENT)) 
	{
		/* 停止定时事件 */
		StopSDO_TIMER(line);
		/* 内部中止状态 */
		d->transfers[line].state = SDO_ABORTED_INTERNAL;
		/* 故障码 */
		d->transfers[line].abortCode = abortCode;
	}
	
	MSG_WAR(0x3A22, "Sending SDO abort ", 0);
	
	/* 发送SDO中止报文 */
	err = sendSDOabort(d, whoami, CliServNbr, index, subIndex, abortCode);
	if(err) 
	{
		MSG_WAR(0x3A23, "Unable to send the SDO abort", 0);
		return 0xFF;
	}
	
	return 0;
}

/* 复位该SDO传输通道 */
void resetSDOline(CO_Data *d, UNS8 line)
{
	UNS32 i;
	
	MSG_WAR(0x3A25, "reset SDO line nb : ", line);
	
	/* 初始化该传输通道为复位状态 */
	initSDOline(d, line, 0, 0, 0, SDO_RESET);
	
	/* 清空该传输通道缓冲区 */
	for(i = 0; i < SDO_MAX_LENGTH_TRANSFER; i++)
	{
		d->transfers[line].data[i] = 0;
	}
	
	/* 清空该SDO归属，即服务器还是客户端 */
	d->transfers[line].whoami = 0;
	/* 清空该SDO传输通道上的故障码 */
	d->transfers[line].abortCode = 0;
}

/* 初始化该SDO传输通道 */
UNS8 initSDOline(CO_Data *d, UNS8 line, UNS8 CliServNbr, UNS16 index, UNS8 subIndex, UNS8 state)
{
	MSG_WAR(0x3A25, "init SDO line nb : ", line);
	
	/* 判断是否该SDO传输通道在下载/上传/块下载/块上传过程中 */
	if(state == SDO_DOWNLOAD_IN_PROGRESS || state == SDO_UPLOAD_IN_PROGRESS || 
		 state == SDO_BLOCK_DOWNLOAD_IN_PROGRESS || state == SDO_BLOCK_UPLOAD_IN_PROGRESS)
	{
		/* 启动该传输通道定时事件 */
		StartSDO_TIMER(line)
	}
	else
	{
		/* 停止该传输通道定时事件 */
		StopSDO_TIMER(line)
	}
	
	/* 按照给的参数进行初始化 */
	d->transfers[line].CliServNbr = CliServNbr;
	d->transfers[line].index = index;
	d->transfers[line].subIndex = subIndex;
	d->transfers[line].state = state;
	d->transfers[line].toggle = 0;
	d->transfers[line].count = 0;
	d->transfers[line].offset = 0;
	d->transfers[line].peerCRCsupport = 0;
	d->transfers[line].blksize = 0;
	d->transfers[line].ackseq = 0;
	d->transfers[line].objsize = 0;
	d->transfers[line].lastblockoffset = 0;
	d->transfers[line].seqno = 0;
	d->transfers[line].endfield = 0;
	d->transfers[line].rxstep = RXSTEP_INIT;
	d->transfers[line].dataType = 0;
	d->transfers[line].Callback = NULL;
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	free(d->transfers[line].dynamicData);
	d->transfers[line].dynamicData = 0;
	d->transfers[line].dynamicDataSize = 0;
#endif
	return 0;
}

/* 获取空闲传输通道 */
UNS8 getSDOfreeLine(CO_Data *d, UNS8 whoami, UNS8 *line)
{
	UNS8 i;

	for(i = 0; i < SDO_MAX_SIMULTANEOUS_TRANSFERS; i++)
	{
		if(d->transfers[i].state == SDO_RESET) 
		{
			*line = i;
			d->transfers[i].whoami = whoami;
			return 0;
		}
	}
	
	MSG_ERR(0x1A25, "Too many SDO in progress. Aborted.", i);
	return 0xFF;
}

/* 获取该服务器/客户端正在使用的传输通道 */
UNS8 getSDOlineOnUse(CO_Data *d, UNS8 CliServNbr, UNS8 whoami, UNS8 *line)
{
	UNS8 i;

	/* 遍历所有传输通道 */
	for(i = 0; i < SDO_MAX_SIMULTANEOUS_TRANSFERS; i++)
	{
		/* 该传输通道处于复位状态、内部中止状态，则表示该通道不在使用中 */
		/* 该通道不是第CliServNbr个服务器/客户端 */
		if((d->transfers[i].state != SDO_RESET) && (d->transfers[i].state != SDO_ABORTED_INTERNAL) &&
			 (d->transfers[i].CliServNbr == CliServNbr) && (d->transfers[i].whoami == whoami)) 
		{
			/* 找到了该服务器/客户端所占用的传输通道 */
			if(line) 
			{
				/* 传出通道号 */
				*line = i;
			}
			
			/* 找到了则返回0 */
			return 0;
		}
	}
	
	/* 没找到则返回0xFF */
	return 0xFF;
}

/* 关闭之前获取传输通道 */
UNS8 getSDOlineToClose(CO_Data *d, UNS8 CliServNbr, UNS8 whoami, UNS8 *line)
{
	UNS8 i;

	for(i = 0; i < SDO_MAX_SIMULTANEOUS_TRANSFERS; i++)
	{
		if((d->transfers[i].state != SDO_RESET) && (d->transfers[i].CliServNbr == CliServNbr) && (d->transfers[i].whoami == whoami)) 
		{
			if(line) 
			{
				*line = i;
			}
			return 0;
		}
	}
	return 0xFF;
}

/* 关闭SDO传输通道 */
UNS8 closeSDOtransfer (CO_Data* d, UNS8 nodeId, UNS8 whoami)
{
	UNS8 err;
	UNS8 line;   
	UNS8 CliNbr;
	
	/* 通过节点ID获取这是第几个客户端 */
	CliNbr = GetSDOClientFromNodeId(d, nodeId);
	if(CliNbr >= 0xFE)
	{
		return SDO_ABORTED_INTERNAL;
	}

	/* 关闭之前获取传输通道 */
	err = getSDOlineToClose(d, CliNbr, whoami, &line);
	if(err) 
	{
		MSG_WAR(0x2A30, "No SDO communication to close", 0);
		return 0xFF;
	}
	/* 关闭(复位)该SDO传输通道 */
	resetSDOline(d, line);
	return 0;
}

/* 获取SDO传输通道中的字节数 */
UNS8 getSDOlineRestBytes(CO_Data *d, UNS8 line, UNS32 *nbBytes)
{
	if(d->transfers[line].count == 0)
		*nbBytes = 0;
	else
		*nbBytes = d->transfers[line].count - d->transfers[line].offset;
	
	return 0;
}

/* 设置SDO传输通道剩余字节数 */
UNS8 setSDOlineRestBytes(CO_Data *d, UNS8 line, UNS32 nbBytes)
{
#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
	if(nbBytes > SDO_MAX_LENGTH_TRANSFER) 
	{
		MSG_ERR(0x1A35,"SDO Size of data too large. Exceed SDO_MAX_LENGTH_TRANSFER", nbBytes);
		return 0xFF;
	}
#endif
	d->transfers[line].count = nbBytes;
	return 0;
}

/* 构建并发送SDO报文 */
UNS8 sendSDO(CO_Data *d, UNS8 whoami, UNS8 CliServNbr, UNS8 *pData)
{
	UNS16 offset;
	UNS8 i;
	Message m;

	MSG_WAR(0x3A38, "sendSDO",0);
	
	/* 只有运行状态下才可以使用PDO报文 */
	if(!((d->nodeState == Operational) || (d->nodeState == Pre_operational))) 
	{
		MSG_WAR(0x2A39, "unable to send the SDO (not in op or pre-op mode", d->nodeState);
		return 0xFF;
	}

	/* 服务器->客户端COB-ID */
	if(whoami == SDO_SERVER)	
	{
		offset = d->firstIndex->SDO_SVR;
		if((offset == 0) || ((offset + CliServNbr) > d->lastIndex->SDO_SVR)) 
		{
			MSG_ERR(0x1A42, "SendSDO : SDO server not found", 0);
			return 0xFF;
		}
		m.cob_id = (UNS16) *((UNS32*) d->objdict[offset + CliServNbr].pSubindex[2].pObject);
		MSG_WAR(0x3A41, "I am server Tx cobId : ", m.cob_id);
	}
	else 
	{
		/* 客户端->服务器COB-ID */
		offset = d->firstIndex->SDO_CLT;
		if((offset == 0) || ((offset + CliServNbr) > d->lastIndex->SDO_CLT)) 
		{
			MSG_ERR(0x1A42, "SendSDO : SDO client not found", 0);
			return 0xFF;
		}
		m.cob_id = (UNS16) *((UNS32*) d->objdict[offset + CliServNbr].pSubindex[1].pObject);
		MSG_WAR(0x3A41, "I am client Tx cobId : ", m.cob_id);
	}
	
	m.rtr = NOT_A_REQUEST;
	m.len = 8;
	for(i = 0; i < 8; i++) 
	{
		m.data[i] =  pData[i];
	}
	return canSend(d->canHandle, &m);
}

/* 发送SDO中止报文 */
UNS8 sendSDOabort(CO_Data* d, UNS8 whoami, UNS8 CliServNbr, UNS16 index, UNS8 subIndex, UNS32 abortCode)
{
	UNS8 data[8];
	UNS8 ret;

	MSG_WAR(0x2A50,"Sending SDO abort ", abortCode);
	
	data[0] = 0x80;
	data[1] = index & 0xFF;
	data[2] = (index >> 8) & 0xFF;
	data[3] = subIndex;
	data[4] = (UNS8)(abortCode & 0xFF);
	data[5] = (UNS8)((abortCode >> 8) & 0xFF);
	data[6] = (UNS8)((abortCode >> 16) & 0xFF);
	data[7] = (UNS8)((abortCode >> 24) & 0xFF);
	ret = sendSDO(d, whoami, CliServNbr, data);

	return ret;
}

/* 处理SDO */
UNS8 proceedSDO(CO_Data *d, Message *m)
{
	UNS8 err;
	UNS8 cs;
	UNS8 line;
	UNS32 nbBytes;
	UNS8 nodeId = 0;
	UNS8 CliServNbr;
	UNS8 whoami = SDO_UNKNOWN;
	UNS32 errorCode;
	UNS8 data[8];
	UNS16 index;
	UNS8 subIndex;
	UNS32 abortCode;
	UNS32 i;
	UNS8	j;
	UNS32 *pCobId = NULL;
	UNS16 offset;
	UNS16 lastIndex;
	UNS8 SubCommand;
  UNS8 SeqNo;
  UNS8 AckSeq;
	UNS8 NbBytesNoData;

	MSG_WAR(0x3A60, "proceedSDO ", 0);
	whoami = SDO_UNKNOWN;
	
	/* 第一个SDO服务器在字典中的下标 */
	offset = d->firstIndex->SDO_SVR;
	/* 最后一个SDO服务器在字典中的下标 */
	lastIndex = d->lastIndex->SDO_SVR;
	
	j = 0;
	/* 判断一下，SDO服务器是否在字典中被配置 */
	if(offset)
	{
		/* 遍历所有SDO服务器 */
		while(offset <= lastIndex) 
		{
			/* 没有子索引说明没有配置完整 */
			if(d->objdict[offset].bSubCount <= 1) 
			{
				MSG_ERR(0x1A61, "Subindex 1  not found at index ", 0x1200 + j);
				return 0xFF;
			}

			/* 客户端->服务器用的SDO */
			pCobId = (UNS32*) d->objdict[offset].pSubindex[1].pObject;
			/* 对比一下COB-ID，如果匹配说明该节点为服务器 */
			if(*pCobId == UNS16_LE(m->cob_id)) 
			{
				whoami = SDO_SERVER;
				MSG_WAR(0x3A62, "proceedSDO. I am server. index : ", 0x1200 + j);
				CliServNbr = j;
				break;
			}
			j++;
			offset++;
		}
	}
	
	/* 如果该节点不是服务器，则判断该节点是否为客户端 */
	if(whoami == SDO_UNKNOWN) 
	{
		/* 第一个发送SDO在字典中的下标 */
		offset = d->firstIndex->SDO_CLT;
		/* 最后一个发送SDO在字典中的下标 */
		lastIndex = d->lastIndex->SDO_CLT;
		
		j = 0;
		/* 判断一下，SDO客户端是否在字典中被配置 */
		if(offset)
		{
			/* 遍历所有SDO客户端 */
			while(offset <= lastIndex) 
			{
				/* 小于3个子索引说明没有配置完整 */
				if(d->objdict[offset].bSubCount <= 3) 
				{
					MSG_ERR(0x1A63, "Subindex 3  not found at index ", 0x1280 + j);
					return 0xFF;
				}
				/* 服务器->客户端用的SDO */
				pCobId = (UNS32*)d->objdict[offset].pSubindex[2].pObject;
				/* 对比一下COB-ID，如果匹配说明该节点为客户端 */
				if(*pCobId == UNS16_LE(m->cob_id)) 
				{
					whoami = SDO_CLIENT;
					MSG_WAR(0x3A64, "proceedSDO. I am client index : ", 0x1280 + j);
					CliServNbr = j;
					nodeId = *((UNS8*) d->objdict[offset].pSubindex[3].pObject);
					break;
				}
				j++;
				offset++;
			}
		}
	}
	/* 该报文的COB-ID既没被服务器配置也没被客户端配置 */
	if(whoami == SDO_UNKNOWN) 
	{
		return 0xFF;
	}

	/* SDO报文必须为8字节 */
	if((*m).len != 8) 
	{
		MSG_ERR(0x1A67, "Error size SDO", 0);
		failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_GENERAL_ERROR);
		return 0xFF;
	}

	/* 打印一下调试信息 */
	if(whoami == SDO_CLIENT) 
	{
		MSG_WAR(0x3A68, "I am CLIENT number ", CliServNbr);
	}
	else 
	{
		MSG_WAR(0x3A69, "I am SERVER number ", CliServNbr);
	}

	/* 获取该服务器/客户端正在使用的传输通道 */
	/* 该服务器/客户端占用了传输通道并可以使用则返回0x00，否则返回0xFF */
	err = getSDOlineOnUse(d, CliServNbr, whoami, &line);

	/* 给cs赋一个初始值 */
	cs = 0xFF; 
	
	/* 该服务器/客户端占用了传输通道并可以使用 */
	if(!err)
	{
		/* 如果是该节点是服务器，并且该传输通道正在块下载过程中 */
		if(((whoami == SDO_SERVER) && (d->transfers[line].state == SDO_BLOCK_DOWNLOAD_IN_PROGRESS)) ||
			/* 如果是该节点是客户端，并且该传输通道正在块上传过程中 */
			 ((whoami == SDO_CLIENT) && (d->transfers[line].state == SDO_BLOCK_UPLOAD_IN_PROGRESS))) 
		{
			/* 首字节0x80时为中止帧 */
			if(m->data[0] == 0x80)
				cs = 4;
			else
				cs = 6;
		}
	}
	
	/* 该帧不是中止帧/块下载/块上传 */
	if(cs == 0xFF)
	{
		/* 获取SDO报文首字节的高3位，即SDO报文类型 */	
		cs = getSDOcs(m->data[0]);
	}

	/* 判断SDO报文类型 */
	switch(cs) 
	{
		case 0:
			/* 客户端->服务器 cs为0表示域分段下载 */
			if(whoami == SDO_SERVER) 
			{
				/* 接收SDO通道正在下载中 */
				if(!err)
				{
					err = d->transfers[line].state != SDO_DOWNLOAD_IN_PROGRESS;
				}
				if(err) 
				{
					MSG_ERR(0x1A70, "SDO error : Received download segment for unstarted trans. index 0x1200 + ", CliServNbr);
					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				
				/* 重启超时事件定时 */
				RestartSDO_TIMER(line)
				
				MSG_WAR(0x3A71, "Received SDO download segment defined at index 0x1200 + ", CliServNbr);
				
				index = d->transfers[line].index;
				subIndex = d->transfers[line].subIndex;
				/* 校验同步位 */
				if(d->transfers[line].toggle != getSDOt(m->data[0])) 
				{
					MSG_ERR(0x1A72, "SDO error : Toggle error : ", getSDOt(m->data[0]));
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
					return 0xFF;
				}
				
				/* 下载字节数 */
				nbBytes = 7 - getSDOn3(m->data[0]);
				
				/* 将数据从SDO数据包中拷贝到SDO传输通道缓冲区中 */
				err = SDOtoLine(d, line, nbBytes, (*m).data + 1);
				if(err) 
				{
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
					return 0xFF;
				}
				
				/* 发送响应包 */
				data[0] = (1 << 5) | (d->transfers[line].toggle << 4);
				for(i = 1; i < 8; i++)
				{
					data[i] = 0;
				}
				
				MSG_WAR(0x3A73, "SDO. Send response to download request defined at index 0x1200 + ", CliServNbr);
				sendSDO(d, whoami, CliServNbr, data);
				
				/* 将同步位翻转 */
				d->transfers[line].toggle = ! d->transfers[line].toggle & 1;
				/* 最后一段 */
				if(getSDOc(m->data[0])) 
				{
					/* 从SDO传输通道数据缓冲区中将数据存储到字典中 */
					errorCode = SDOlineToObjdict(d, line);
					if(errorCode) 
					{
						MSG_ERR(0x1A54, "SDO error : Unable to copy the data in the object dictionary", 0);
						failedSDO(d, CliServNbr, whoami, index, subIndex, errorCode);
						return 0xFF;
					}
					/* 重启SDO传输通道 */
					resetSDOline(d, line);
					MSG_WAR(0x3A74, "SDO. End of download defined at index 0x1200 + ", CliServNbr);
				}
			}
			else 
			{ /* if CLIENT */
				/* I am CLIENT */
				/* It is a request for a previous upload segment. We should find a line opened for this.*/
				if (!err)
					err = d->transfers[line].state != SDO_UPLOAD_IN_PROGRESS;
				if (err) {
					MSG_ERR(0x1A75, "SDO error : Received segment response for unknown trans. from nodeId", nodeId);
					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* Reset the wathdog */
				RestartSDO_TIMER(line)
					index = d->transfers[line].index;
				subIndex = d->transfers[line].subIndex;
				/* test of the toggle; */
				if (d->transfers[line].toggle != getSDOt(m->data[0])) {
					MSG_ERR(0x1A76, "SDO error : Received segment response Toggle error. from nodeId", nodeId);
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
					return 0xFF;
				}
				/* nb of data to be uploaded */
				nbBytes = 7 - getSDOn3(m->data[0]);
				/* Storing the data in the line structure. */
				err = SDOtoLine(d, line, nbBytes, (*m).data + 1);
				if (err) {
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
					return 0xFF;
				}
				/* Inverting the toggle for the next segment. */
				d->transfers[line].toggle = ! d->transfers[line].toggle & 1;
				/* If it was the last segment,*/
				if ( getSDOc(m->data[0])) {
					/* Put in state finished */
					/* The code is safe for the case e=s=0 in initiate frame. */
					StopSDO_TIMER(line)
						d->transfers[line].state = SDO_FINISHED;
					if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);

					MSG_WAR(0x3A77, "SDO. End of upload from node : ", nodeId);
				}
				else { /* more segments to receive */
					/* Sending the request for the next segment. */
					data[0] = (3 << 5) | (d->transfers[line].toggle << 4);
					for (i = 1 ; i < 8 ; i++)
						data[i] = 0;
					sendSDO(d, whoami, CliServNbr, data);
					MSG_WAR(0x3A78, "SDO send upload segment request to nodeId", nodeId);
				}
			} /* End if CLIENT */
			break;
		
		case 1:
			/* 客户端->服务器 cs为1表示启动域下载 */
			if(whoami == SDO_SERVER) 
			{
				/* 获取启动域下载SDO报文第二到第三个字节，即索引 */
				index = getSDOindex(m->data[1], m->data[2]);
				/* 获取启动域下载SDO报文第四个字节，即子索引 */
				subIndex = getSDOsubIndex(m->data[3]);
				
				MSG_WAR(0x3A79, "Received SDO Initiate Download (to store data) defined at index 0x1200 + ", CliServNbr);
				MSG_WAR(0x3A80, "Writing at index : ", index);
				MSG_WAR(0x3A80, "Writing at subIndex : ", subIndex);

				/* 如果该服务器已经占用了传输通道， */
				if(!err) 
				{
					MSG_ERR(0x1A81, "SDO error : Transmission yet started.", 0);
					/* 复位该传输通道并发出中止报文 */
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* 找一个空闲的传输通道 */
				err = getSDOfreeLine(d, whoami, &line);
				/* 如果没找到 */
				if(err)
				{
					/* 复位该传输通道并发出中止报文 */
					MSG_ERR(0x1A82, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* 初始化该传输通道，第几个服务器/客户端，索引，子索引，正在下载 */
				initSDOline(d, line, CliServNbr, index, subIndex, SDO_DOWNLOAD_IN_PROGRESS);

				/* 获取SDO报文首字节的bit1，即e 0表示正常传送 1表示加速传送 */
				/* 加速传送 */
				if(getSDOe(m->data[0])) 
				{ 
					/* 获取传送的字节数 */
					nbBytes = 4 - getSDOn2(m->data[0]);
					/* 存储传输字节数 */
					d->transfers[line].count = nbBytes;
					/* 把接收到的数据放到SDO传输通道的缓冲区中 */
					err = SDOtoLine(d, line, nbBytes, (*m).data + 4);
					if(err) 
					{
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}

					MSG_WAR(0x3A83, "SDO Initiate Download is an expedited transfer. Finished. ", 0);
					
					/* 将SDO传输通道缓冲区中的数据放到字典中 */
					errorCode = SDOlineToObjdict(d, line);
					if(errorCode) 
					{
						MSG_ERR(0x1A84, "SDO error : Unable to copy the data in the object dictionary", 0);
						failedSDO(d, CliServNbr, whoami, index, subIndex, errorCode);
						return 0xFF;
					}
					/* 复位该传输通道 */
					resetSDOline(d, line);
				}
				/* 正常传送 */
				else 
				{
					/* 获取SDO报文首字节的bit0，即s 0表示数据长度未指明 1表示数据长度指明 */
					/* 指明长度 */
					if(getSDOs(m->data[0])) 
					{
						/* 长度 */
						nbBytes = (m->data[4]) + ((UNS32)(m->data[5]) << 8) + ((UNS32)(m->data[6]) << 16) + ((UNS32)(m->data[7]) << 24);
						/* 设置SDO传输通道字节数 */
						err = setSDOlineRestBytes(d, line, nbBytes);
						if(err) 
						{
							failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
							return 0xFF;
						}
					}
				}
				/* 响应 */
				data[0] = 3 << 5;
				data[1] = index & 0xFF;
				data[2] = (index >> 8) & 0xFF;
				data[3] = subIndex;
				for(i = 4; i < 8; i++)
				{
					data[i] = 0;
				}
				sendSDO(d, whoami, CliServNbr, data);
			}
			else 
			{
				/* I am CLIENT */
				/* It is a response for a previous download segment. We should find a line opened for this. */
				if (!err)
					err = d->transfers[line].state != SDO_DOWNLOAD_IN_PROGRESS;
				if (err) {
					MSG_ERR(0x1A85, "SDO error : Received segment response for unknown trans. from nodeId", nodeId);
					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* Reset the wathdog */
				RestartSDO_TIMER(line)
					index = d->transfers[line].index;
				subIndex = d->transfers[line].subIndex;
				/* test of the toggle; */
				if (d->transfers[line].toggle != getSDOt(m->data[0])) {
					MSG_ERR(0x1A86, "SDO error : Received segment response Toggle error. from nodeId", nodeId);
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
					return 0xFF;
				}

				/* End transmission or downloading next segment. We need to know if it will be the last one. */
				getSDOlineRestBytes(d, line, &nbBytes);
				if (nbBytes == 0) {
					MSG_WAR(0x3A87, "SDO End download. segment response received. OK. from nodeId", nodeId);
					StopSDO_TIMER(line)
						d->transfers[line].state = SDO_FINISHED;
					if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);
					return 0x00;
				}
				/* At least one transfer to send.	*/
				if (nbBytes > 7) {
					/* several segments to download.*/
					/* code to send the next segment. (cs = 0; c = 0) */
					d->transfers[line].toggle = ! d->transfers[line].toggle & 1;
					data[0] = (d->transfers[line].toggle << 4);
					err = lineToSDO(d, line, 7, data + 1);
					if (err) {
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
				}
				else {
					/* Last segment. */
					/* code to send the last segment. (cs = 0; c = 1)*/
					d->transfers[line].toggle = ! d->transfers[line].toggle & 1;
					data[0] = (UNS8)((d->transfers[line].toggle << 4) | ((7 - nbBytes) << 1) | 1);
					err = lineToSDO(d, line, nbBytes, data + 1);
					if (err) {
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					for (i = nbBytes + 1 ; i < 8 ; i++)
						data[i] = 0;
				}
				MSG_WAR(0x3A88, "SDO sending download segment to nodeId", nodeId);
				sendSDO(d, whoami, CliServNbr, data);
			} /* end if I am a CLIENT */
			break;

		case 2:
			/* I am SERVER */
			/* Receive of an initiate upload.*/
			if (whoami == SDO_SERVER) {
				index = getSDOindex(m->data[1],m->data[2]);
				subIndex = getSDOsubIndex(m->data[3]);
				MSG_WAR(0x3A89, "Received SDO Initiate upload (to send data) defined at index 0x1200 + ",
						CliServNbr);
				MSG_WAR(0x3A90, "Reading at index : ", index);
				MSG_WAR(0x3A91, "Reading at subIndex : ", subIndex);
				/* Search if a SDO transfer have been yet initiated*/
				if (! err) {
					MSG_ERR(0x1A92, "SDO error : Transmission yet started at line : ", line);
					MSG_WAR(0x3A93, "Server Nbr = ", CliServNbr);
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* No line on use. Great !*/
				/* Try to open a new line.*/
				err = getSDOfreeLine( d, whoami, &line );
				if (err) {
					MSG_ERR(0x1A71, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				initSDOline(d, line, CliServNbr, index, subIndex, SDO_UPLOAD_IN_PROGRESS);
				/* Transfer data from dictionary to the line structure. */
				errorCode = objdictToSDOline(d, line);

				if (errorCode) {
					MSG_ERR(0x1A94, "SDO error : Unable to copy the data from object dictionary. Err code : ",
							errorCode);
					failedSDO(d, CliServNbr, whoami, index, subIndex, errorCode);
					return 0xFF;
				}
				/* Preparing the response.*/
				getSDOlineRestBytes(d, line, &nbBytes);	/* Nb bytes to transfer ? */
				if (nbBytes > 4) {
					/* normal transfer. (segmented). */
					/* code to send the initiate upload response. (cs = 2) */
					data[0] = (2 << 5) | 1;
					data[1] = index & 0xFF;        /* LSB */
					data[2] = (index >> 8) & 0xFF; /* MSB */
					data[3] = subIndex;
					data[4] = (UNS8) nbBytes;
					data[5] = (UNS8) (nbBytes >> 8);
					data[6] = (UNS8) (nbBytes >> 16);
					data[7] = (UNS8) (nbBytes >> 24);
 					MSG_WAR(0x3A95, "SDO. Sending normal upload initiate response defined at index 0x1200 + ", nodeId);
					sendSDO(d, whoami, CliServNbr, data);
				}
				else {
					/* Expedited upload. (cs = 2 ; e = 1) */
					data[0] = (UNS8)((2 << 5) | ((4 - nbBytes) << 2) | 3);
					data[1] = index & 0xFF;        /* LSB */
					data[2] = (index >> 8) & 0xFF; /* MSB */
					data[3] = subIndex;
					err = lineToSDO(d, line, nbBytes, data + 4);
					if (err) {
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					for (i = 4 + nbBytes ; i < 8 ; i++)
						data[i] = 0;
					MSG_WAR(0x3A96, "SDO. Sending expedited upload initiate response defined at index 0x1200 + ",
							CliServNbr);
					sendSDO(d, whoami, CliServNbr, data);
					/* Release the line.*/
					resetSDOline(d, line);
				}
			} /* end if I am SERVER*/
			else {
				/* I am CLIENT */
				/* It is the response for the previous initiate upload request.*/
				/* We should find a line opened for this. */
				if (!err)
					err = d->transfers[line].state != SDO_UPLOAD_IN_PROGRESS;
				if (err) {
					MSG_ERR(0x1A97, "SDO error : Received response for unknown upload request from nodeId", nodeId);
					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* Reset the wathdog */
				RestartSDO_TIMER(line)
					index = d->transfers[line].index;
				subIndex = d->transfers[line].subIndex;

				if (getSDOe(m->data[0])) { /* If SDO expedited */
					/* nb of data to be uploaded */
					nbBytes = 4 - getSDOn2(m->data[0]);
					/* Storing the data in the line structure. */
					err = SDOtoLine(d, line, nbBytes, (*m).data + 4);
					if (err) {
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					/* SDO expedited -> transfer finished. data are available via  getReadResultNetworkDict(). */
					MSG_WAR(0x3A98, "SDO expedited upload finished. Response received from node : ", nodeId);
					StopSDO_TIMER(line)
						d->transfers[line].count = nbBytes;
					d->transfers[line].state = SDO_FINISHED;
					if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);
					return 0;
				}
				else { /* So, if it is not an expedited transfer */
					/* Storing the nb of data to receive. */
					if (getSDOs(m->data[0])) {
						nbBytes = m->data[4] + ((UNS32)(m->data[5])<<8) + ((UNS32)(m->data[6])<<16) + ((UNS32)(m->data[7])<<24);
						err = setSDOlineRestBytes(d, line, nbBytes);
						if (err) {
							failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
							return 0xFF;
						}
					}
					/* Requesting next segment. (cs = 3) */
					data[0] = 3 << 5;
					for (i = 1 ; i < 8 ; i++)
						data[i] = 0;
					MSG_WAR(0x3A99, "SDO. Sending upload segment request to node : ", nodeId);
					sendSDO(d, whoami, CliServNbr, data);
				}
			} /* End if CLIENT */
			break;

		case 3:
			/* I am SERVER */
			if (whoami == SDO_SERVER) {
				/* Receiving a upload segment. */
				/* A SDO transfer should have been yet initiated. */
				if (!err)
					err = d->transfers[line].state != SDO_UPLOAD_IN_PROGRESS;
				if (err) {
					MSG_ERR(0x1AA0, "SDO error : Received upload segment for unstarted trans. index 0x1200 + ",
							CliServNbr);
					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* Reset the wathdog */
				RestartSDO_TIMER(line)
					MSG_WAR(0x3AA1, "Received SDO upload segment defined at index 0x1200 + ", CliServNbr);
				index = d->transfers[line].index;
				subIndex = d->transfers[line].subIndex;
				/* Toggle test.*/
				if (d->transfers[line].toggle != getSDOt(m->data[0])) {
					MSG_ERR(0x1AA2, "SDO error : Toggle error : ", getSDOt(m->data[0]));
					failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
					return 0xFF;
				}
				/* Uploading next segment. We need to know if it will be the last one. */
				getSDOlineRestBytes(d, line, &nbBytes);
				if (nbBytes > 7) {
					/* The segment to transfer is not the last one.*/
					/* code to send the next segment. (cs = 0; c = 0) */
					data[0] = (d->transfers[line].toggle << 4);
					err = lineToSDO(d, line, 7, data + 1);
					if (err) {
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					/* Inverting the toggle for the next tranfert. */
					d->transfers[line].toggle = ! d->transfers[line].toggle & 1;
					MSG_WAR(0x3AA3, "SDO. Sending upload segment defined at index 0x1200 + ", CliServNbr);
					sendSDO(d, whoami, CliServNbr, data);
				}
				else {
					/* Last segment. */
					/* code to send the last segment. (cs = 0; c = 1) */
					data[0] = (UNS8)((d->transfers[line].toggle << 4) | ((7 - nbBytes) << 1) | 1);
					err = lineToSDO(d, line, nbBytes, data + 1);
					if (err) {
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					for (i = nbBytes + 1 ; i < 8 ; i++)
						data[i] = 0;
					MSG_WAR(0x3AA4, "SDO. Sending last upload segment defined at index 0x1200 + ", CliServNbr);
					sendSDO(d, whoami, CliServNbr, data);
					/* Release the line */
					resetSDOline(d, line);
				}
			}
			/* 服务器->客户端 cs为3表示启动域下载响应 */
			else 
			{
				/* 该通道存在，并且在域分段下载过程中 */
				if(!err)
				{
					err = d->transfers[line].state != SDO_DOWNLOAD_IN_PROGRESS;
				}
				if(err) 
				{
					MSG_ERR(0x1AA5, "SDO error : Received response for unknown download request from nodeId", nodeId);
					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					return 0xFF;
				}
				/* 重启定时器 */
				RestartSDO_TIMER(line)
				index = d->transfers[line].index;
				subIndex = d->transfers[line].subIndex;
				/* 获取SDO传输通道剩余字节数 */
				getSDOlineRestBytes(d, line, &nbBytes);
				/* 传输完成 */
				if(nbBytes == 0) 
				{
					MSG_WAR(0x3AA6, "SDO End download expedited. Response received. from nodeId", nodeId);
					/* 停止定时事件 */
					StopSDO_TIMER(line)
					d->transfers[line].state = SDO_FINISHED;
					/* 调用回调函数 */
					if(d->transfers[line].Callback) 
					{
						(*d->transfers[line].Callback)(d,nodeId);
					}
					return 0x00;
				}
				/* 字节数大于7，说明不是最后一段 */
				if(nbBytes > 7) 
				{
					/* 翻转toggle位来简单同步 */
					data[0] = (d->transfers[line].toggle << 4);
					/* 将数据从传输通道缓冲区中拷贝到data中 */
					err = lineToSDO(d, line, 7, data + 1);
					if(err) 
					{
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
				}
				/* 小于7，说明是最后一段 */
				else 
				{
					/* toggle位翻转，c=1，设置n位 */
					data[0] = (UNS8)((d->transfers[line].toggle << 4) | ((7 - nbBytes) << 1) | 1);
					/* 将数据从传输通道缓冲区中拷贝到data中 */
					err = lineToSDO(d, line, nbBytes, data + 1);
					if(err) 
					{
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					for(i = nbBytes + 1 ; i < 8 ; i++)
						data[i] = 0;
				}
				MSG_WAR(0x3AA7, "SDO sending download segment to nodeId", nodeId);
				/* 发送SDO报文 */
				sendSDO(d, whoami, CliServNbr, data);
			}
			break;

		case 4:
			abortCode = (UNS32)m->data[4] | ((UNS32)m->data[5] << 8) | ((UNS32)m->data[6] << 16) | ((UNS32)m->data[7] << 24);
			/* Received SDO abort. */
			if (whoami == SDO_SERVER) {
				if (!err) {
					resetSDOline( d, line );
					MSG_WAR(0x3AA8, "SD0. Received SDO abort. Line released. Code : ", abortCode);
				}
				else
					MSG_WAR(0x3AA9, "SD0. Received SDO abort. No line found. Code : ", abortCode);
				/* Tips : The end user has no way to know that the server node has received an abort SDO. */
				/* Its is ok, I think.*/
			}
			else { /* If I am CLIENT */
				if (!err) {
					/* The line *must* be released by the core program. */
					StopSDO_TIMER(line)
						d->transfers[line].state = SDO_ABORTED_RCV;
					d->transfers[line].abortCode = abortCode;
					MSG_WAR(0x3AB0, "SD0. Received SDO abort. Line state ABORTED. Code : ", abortCode);
					if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);
				}
				else
					MSG_WAR(0x3AB1, "SD0. Received SDO abort. No line found. Code : ", abortCode);
			}
			break;
		case 5: /* Command specifier for data transmission - the client or server is the data producer */
			SubCommand = getSDOblockSC(m->data[0]);
			if (whoami == SDO_SERVER) { /* Server block upload */
				if (SubCommand == SDO_BCS_INITIATE_UPLOAD_REQUEST) {
				    index = getSDOindex(m->data[1],m->data[2]);
				    subIndex = getSDOsubIndex(m->data[3]);
				    MSG_WAR(0x3AB2, "Received SDO Initiate block upload defined at index 0x1200 + ",
						CliServNbr);
				    MSG_WAR(0x3AB3, "Reading at index : ", index);
				    MSG_WAR(0x3AB4, "Reading at subIndex : ", subIndex);
				    /* Search if a SDO transfer have been yet initiated */
				    if (! err) {
					    MSG_ERR(0x1A93, "SDO error : Transmission yet started at line : ", line);
					    MSG_WAR(0x3AB5, "Server Nbr = ", CliServNbr);
					    failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
					    return 0xFF;
				    }
				    /* No line on use. Great !*/
				    /* Try to open a new line.*/
				    err = getSDOfreeLine( d, whoami, &line );
				    if (err) {
					    MSG_ERR(0x1A73, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
					    failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
					    return 0xFF;
				    }
				    initSDOline(d, line, CliServNbr, index, subIndex, SDO_BLOCK_UPLOAD_IN_PROGRESS);
                    d->transfers[line].peerCRCsupport = ((m->data[0])>>2) & 1;
                    d->transfers[line].blksize = m->data[4];
				    /* Transfer data from dictionary to the line structure. */
				    errorCode = objdictToSDOline(d, line);
				    if (errorCode) {
					    MSG_ERR(0x1A95, "SDO error : Unable to copy the data from object dictionary. Err code : ",
							errorCode);
					    failedSDO(d, CliServNbr, whoami, index, subIndex, errorCode);
					    return 0xFF;
				    }
 				    /* Preparing the response.*/
				    getSDOlineRestBytes(d, line, &nbBytes);	/* get Nb bytes to transfer */
                    d->transfers[line].objsize = nbBytes;
                    data[0] = (6 << 5) | (1 << 1) | SDO_BSS_INITIATE_UPLOAD_RESPONSE;
					data[1] = index & 0xFF;        /* LSB */
					data[2] = (index >> 8) & 0xFF; /* MSB */
					data[3] = subIndex;
					data[4] = (UNS8) nbBytes;
					data[5] = (UNS8) (nbBytes >> 8);
					data[6] = (UNS8) (nbBytes >> 16);
					data[7] = (UNS8) (nbBytes >> 24);
					MSG_WAR(0x3A9A, "SDO. Sending normal block upload initiate response defined at index 0x1200 + ", nodeId);
					sendSDO(d, whoami, CliServNbr, data);
                }
				else if (SubCommand == SDO_BCS_END_UPLOAD_REQUEST) {
				    MSG_WAR(0x3AA2, "Received SDO block END upload request defined at index 0x1200 + ", CliServNbr);
 				    /* A SDO transfer should have been yet initiated. */
				    if (!err)
					    err = d->transfers[line].state != SDO_BLOCK_UPLOAD_IN_PROGRESS;
				    if (err) {
					    MSG_ERR(0x1AA1, "SDO error : Received block upload request for unstarted trans. index 0x1200 + ",
							    CliServNbr);
					    failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					    return 0xFF;
				    }
                    /* Release the line */
					resetSDOline(d, line);
                }
				else if ((SubCommand == SDO_BCS_UPLOAD_RESPONSE) || (SubCommand == SDO_BCS_START_UPLOAD)) {
 				    /* A SDO transfer should have been yet initiated. */
				    if (!err)
					    err = d->transfers[line].state != SDO_BLOCK_UPLOAD_IN_PROGRESS;
				    if (err) {
					    MSG_ERR(0x1AA1, "SDO error : Received block upload response for unstarted trans. index 0x1200 + ",
							    CliServNbr);
					    failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					    return 0xFF;
				    }
				    /* Reset the wathdog */
				    RestartSDO_TIMER(line);
				    /* Uploading first or next block */
				    index = d->transfers[line].index;
				    subIndex = d->transfers[line].subIndex;
                    if (SubCommand == SDO_BCS_UPLOAD_RESPONSE) {
					    MSG_WAR(0x3AA2, "Received SDO block upload response defined at index 0x1200 + ", CliServNbr);
                        d->transfers[line].blksize = m->data[2];
                        AckSeq = (m->data[1]) & 0x7f;
                        getSDOlineRestBytes(d, line, &nbBytes);
                        if((nbBytes == 0) && (AckSeq == d->transfers[line].seqno)){ /* Si tout est envoyé et confirmé reçu on envoi un block end upload response */
                            data[0] = (6 << 5) | ((d->transfers[line].endfield) << 2) | SDO_BSS_END_UPLOAD_RESPONSE;
                            for (i = 1 ; i < 8 ; i++)
						        data[i] = 0;
					        MSG_WAR(0x3AA5, "SDO. Sending block END upload response defined at index 0x1200 + ", CliServNbr);
					        sendSDO(d, whoami, CliServNbr, data);
                            break;
                        }
                        else
                            d->transfers[line].offset = d->transfers[line].lastblockoffset + 7 * AckSeq;
                        if(d->transfers[line].offset > d->transfers[line].count) { /* Bad AckSeq reveived (too high) */
					        MSG_ERR(0x1AA1, "SDO error : Received upload response with bad ackseq index 0x1200 + ",
							    CliServNbr);
					        failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					        return 0xFF;
                        }
           			}
                    else
					    MSG_WAR(0x3AA2, "Received SDO block START upload defined at index 0x1200 + ", CliServNbr);
                    d->transfers[line].lastblockoffset = (UNS8) d->transfers[line].offset;
                    for(SeqNo = 1 ; SeqNo <= d->transfers[line].blksize ; SeqNo++) {
                        d->transfers[line].seqno = SeqNo;
				        getSDOlineRestBytes(d, line, &nbBytes);
                        if (nbBytes > 7) {
					        /* The segment to transfer is not the last one.*/
 					        data[0] = SeqNo;
					        err = lineToSDO(d, line, 7, data + 1);
					        if (err) {
						        failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						        return 0xFF;
					        }
					        MSG_WAR(0x3AA5, "SDO. Sending upload segment defined at index 0x1200 + ", CliServNbr);
					        sendSDO(d, whoami, CliServNbr, data);
				        }
				        else {
					        /* Last segment is in this block */
					        data[0] = 0x80 | SeqNo;
					        err = lineToSDO(d, line, nbBytes, data + 1);
					        if (err) {
						        failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						        return 0xFF;
					        }
					        for (i = nbBytes + 1 ; i < 8 ; i++)
						        data[i] = 0;
					        MSG_WAR(0x3AA5, "SDO. Sending last upload segment defined at index 0x1200 + ", CliServNbr);
					        sendSDO(d, whoami, CliServNbr, data);
                            d->transfers[line].endfield = (UNS8) (7 - nbBytes);
                            break;
				        }
                    }
                }
			}      /* end if SERVER */
			else { /* if CLIENT (block download) */
                if ((SubCommand == SDO_BSS_INITIATE_DOWNLOAD_RESPONSE) || (SubCommand == SDO_BSS_DOWNLOAD_RESPONSE)) {
                    /* We should find a line opened for this. */
                    if (!err)
                        err = d->transfers[line].state != SDO_BLOCK_DOWNLOAD_IN_PROGRESS;
                    if (err) {
                        MSG_ERR(0x1AAA, "SDO error : Received response for unknown block download request from node id", nodeId);
                        failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
                        return 0xFF;
                    }
                    /* Reset the watchdog */
                    RestartSDO_TIMER(line)
                    if (SubCommand == SDO_BSS_INITIATE_DOWNLOAD_RESPONSE) {
                           index = d->transfers[line].index;
                        subIndex = d->transfers[line].subIndex;
                        d->transfers[line].peerCRCsupport = ((m->data[0])>>2) & 1;
                        d->transfers[line].blksize = m->data[4];
                    }
                    else {
                    	d->transfers[line].blksize = m->data[2];
                        AckSeq = (m->data[1]) & 0x7f;
                        getSDOlineRestBytes(d, line, &nbBytes);
                        if((nbBytes == 0) && (AckSeq == d->transfers[line].seqno)){ /* Si tout est envoyé et confirmé reçu on envoi un block end download request */
                            data[0] = (6 << 5) | ((d->transfers[line].endfield) << 2) | SDO_BCS_END_DOWNLOAD_REQUEST;
                            for (i = 1 ; i < 8 ; i++)
						        data[i] = 0;
					        MSG_WAR(0x3AA5, "SDO. Sending block END download request defined at index 0x1200 + ", CliServNbr);
					        sendSDO(d, whoami, CliServNbr, data);
                            break;
                        }
                        else
                            d->transfers[line].offset = d->transfers[line].lastblockoffset + 7 * AckSeq;
                        if(d->transfers[line].offset > d->transfers[line].count) { /* Bad AckSeq reveived (too high) */
					        MSG_ERR(0x1AA1, "SDO error : Received upload segment with bad ackseq index 0x1200 + ",
							    CliServNbr);
					        failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
					        return 0xFF;
                        }
					}
                 	d->transfers[line].lastblockoffset = (UNS8) d->transfers[line].offset;
                	for(SeqNo = 1 ; SeqNo <= d->transfers[line].blksize ; SeqNo++) {
                        d->transfers[line].seqno = SeqNo;
				        getSDOlineRestBytes(d, line, &nbBytes);
                        if (nbBytes > 7) {
					        /* The segment to transfer is not the last one.*/
 					        data[0] = SeqNo;
					        err = lineToSDO(d, line, 7, data + 1);
					        if (err) {
						        failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						        return 0xFF;
					        }
					        MSG_WAR(0x3AAB, "SDO. Sending download segment to node id ", nodeId);
					        sendSDO(d, whoami, CliServNbr, data);
				        }
				        else {
					        /* Last segment is in this block */
					        data[0] = 0x80 | SeqNo;
					        err = lineToSDO(d, line, nbBytes, data + 1);
					        if (err) {
						        failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_GENERAL_ERROR);
						        return 0xFF;
					        }
					        for (i = nbBytes + 1 ; i < 8 ; i++)
						        data[i] = 0;
					        MSG_WAR(0x3AAB, "SDO. Sending last download segment to node id ", nodeId);
					        sendSDO(d, whoami, CliServNbr, data);
                            d->transfers[line].endfield = (UNS8) (7 - nbBytes);
                            break;
				        }
                    }
				}
				else if (SubCommand == SDO_BSS_END_DOWNLOAD_RESPONSE) {
					MSG_WAR(0x3AAC, "SDO End block download response from nodeId", nodeId);
					StopSDO_TIMER(line)
					d->transfers[line].state = SDO_FINISHED;
					if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);
					return 0x00;
				}
				else {
			    	MSG_ERR(0x1AAB, "SDO error block download : Received wrong subcommand from nodeId", nodeId);
    				failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
	    			return 0xFF;
				}
			}      /* end if CLIENT */
			break;
		case 6: /* Command specifier for data reception - the client or server is the data consumer */
			if (whoami == SDO_SERVER) { /* Server block download */
				if (err) {
					/* Nothing already started */
					SubCommand = (m->data[0]) & 1;
					if (SubCommand != SDO_BCS_INITIATE_DOWNLOAD_REQUEST) {
			    	    MSG_ERR(0x1AAC, "SDO error block download : Received wrong subcommand from node id", nodeId);
    				    failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
	    			    return 0xFF;
				    }
					index = getSDOindex(m->data[1],m->data[2]);
					subIndex = getSDOsubIndex(m->data[3]);
					MSG_WAR(0x3A9B, "Received SDO block download initiate defined at index 0x1200 + ",
						CliServNbr);
					MSG_WAR(0x3A9B, "Writing at index : ", index);
					MSG_WAR(0x3A9B, "Writing at subIndex : ", subIndex);
					/* Try to open a new line. */
					err = getSDOfreeLine( d, whoami, &line );
					if (err) {
						MSG_ERR(0x1A89, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
						failedSDO(d, CliServNbr, whoami, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
						return 0xFF;
					}
					initSDOline(d, line, CliServNbr, index, subIndex, SDO_BLOCK_DOWNLOAD_IN_PROGRESS);
                    d->transfers[line].rxstep = RXSTEP_STARTED;
                    d->transfers[line].peerCRCsupport = ((m->data[0])>>2) & 1;
					if ((m->data[0]) & 2)	/* if data set size is indicated */
                    	d->transfers[line].objsize = (UNS32)m->data[4] + (UNS32)m->data[5]*256 + (UNS32)m->data[6]*256*256 + (UNS32)m->data[7]*256*256*256;
                    data[0] = (5 << 5) | SDO_BSS_INITIATE_DOWNLOAD_RESPONSE;
					data[1] = (UNS8) index;        /* LSB */
					data[2] = (UNS8) (index >> 8); /* MSB */
					data[3] = subIndex;
					data[4] = SDO_BLOCK_SIZE;
					data[5] = data[6] = data[7] = 0;
					MSG_WAR(0x3AAD, "SDO. Sending block download initiate response - index 0x1200 + ", CliServNbr);
					sendSDO(d, whoami, CliServNbr, data);
				}
				else if (d->transfers[line].rxstep == RXSTEP_STARTED) {
					MSG_WAR(0x3A9B, "Received SDO block download data segment - index 0x1200 + ", CliServNbr);
    		    	RestartSDO_TIMER(line)
					SeqNo = m->data[0] & 0x7F;
					if (m->data[0] & 0x80) {	/* Last segment ? */
					    if(SeqNo == (d->transfers[line].seqno + 1)) {
							d->transfers[line].rxstep = RXSTEP_END;
							d->transfers[line].seqno = SeqNo;
							/* Store the data temporary because we don't know yet how many bytes do not contain data */
							memcpy(d->transfers[line].tmpData, m->data, 8);
						}
						data[0] = (5 << 5) | SDO_BSS_DOWNLOAD_RESPONSE;
						data[1] = d->transfers[line].seqno;
						data[2] = SDO_BLOCK_SIZE;
						data[3] = data[4] = data[5] = data[6] = data[7] = 0;
						MSG_WAR(0x3AAE, "SDO. Sending block download response - index 0x1200 + ", CliServNbr);
						sendSDO(d, whoami, CliServNbr, data);
                        d->transfers[line].seqno = 0;
					}
					else {
					   	if (SeqNo == (d->transfers[line].seqno + 1)) {	
							d->transfers[line].seqno = SeqNo;
							/* Store the data in the transfer structure. */
							err = SDOtoLine(d, line, 7, (*m).data + 1);
							if (err) {
								failedSDO(d, CliServNbr, whoami, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
								return 0xFF;
							}
						}
						if (SeqNo == SDO_BLOCK_SIZE) {
							data[0] = (5 << 5) | SDO_BSS_DOWNLOAD_RESPONSE;
							data[1] = d->transfers[line].seqno;
							data[2] = SDO_BLOCK_SIZE;
							data[3] = data[4] = data[5] = data[6] = data[7] = 0;
							MSG_WAR(0x3AAE, "SDO. Sending block download response - index 0x1200 + ", CliServNbr);
							sendSDO(d, whoami, CliServNbr, data);
                            d->transfers[line].seqno = 0;
						}
					}
				}
				else if (d->transfers[line].rxstep == RXSTEP_END) { /* endphase */
					MSG_WAR(0x3A9B, "Received SDO block download end request - index 0x1200 + ", CliServNbr);
					/* here store remaining bytes in tmpData to line, check size and confirm or abort */
					if ((m->data[0] & 1) != SDO_BCS_END_DOWNLOAD_REQUEST) {
		    			MSG_ERR(0x1AAD, "SDO error block download : Received wrong subcommand - index 0x1200 + ", CliServNbr);
    					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
	    				return 0xFF;
					}
    		    	RestartSDO_TIMER(line)
					NbBytesNoData = (m->data[0]>>2) & 0x07;
					/* Store the data in the transfer structure. */
					err = SDOtoLine(d, line, 7-NbBytesNoData, d->transfers[line].tmpData + 1);
					if (err) {
						failedSDO(d, CliServNbr, whoami, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					if(d->transfers[line].objsize){ /* If size was indicated in the initiate request */
						if (d->transfers[line].objsize != d->transfers[line].offset){
		    					MSG_ERR(0x1AAE, "SDO error block download : sizes do not match - index 0x1200 + ", CliServNbr);
    							failedSDO(d, CliServNbr, whoami, d->transfers[line].index, d->transfers[line].subIndex, SDOABT_LOCAL_CTRL_ERROR);
	    						return 0xFF;
						}
					}
					data[0] = (5 << 5) | SDO_BSS_END_DOWNLOAD_RESPONSE;
					for (i = 1 ; i < 8 ; i++)
						data[i] = 0;
					MSG_WAR(0x3AAF, "SDO. Sending block download end response - index 0x1200 + ", CliServNbr);
					sendSDO(d, whoami, CliServNbr, data);
					/* Transfering line data to object dictionary. */
					errorCode = SDOlineToObjdict(d, line);
					if (errorCode) {
						MSG_ERR(0x1AAF, "SDO error : Unable to copy the data in the object dictionary", 0);
						failedSDO(d, CliServNbr, whoami, d->transfers[line].index, d->transfers[line].subIndex, errorCode);
						return 0xFF;
					}
					/* Release of the line */
					resetSDOline(d, line);
					MSG_WAR(0x3AAF, "SDO. End of block download defined at index 0x1200 + ", CliServNbr);
				}
		    }      /* end if SERVER */
		    else { /* if CLIENT (block upload) */
				if (err) {
       				/* Nothing already started */
			    	MSG_ERR(0x1AAD, "SDO error block upload : no transmission started", nodeId);
    				failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
	    			return 0xFF;
				}
    			RestartSDO_TIMER(line)
				if (d->transfers[line].rxstep == RXSTEP_INIT) {
				    if ((m->data[0] & 1) == SDO_BSS_INITIATE_UPLOAD_RESPONSE) {
					    MSG_WAR(0x3A9C, "Received SDO block upload response from node id ", nodeId);
						d->transfers[line].rxstep = RXSTEP_STARTED;
                        d->transfers[line].peerCRCsupport = ((m->data[0])>>2) & 1;
					    if ((m->data[0]) & 2)	/* if data set size is indicated */
                    	    d->transfers[line].objsize = (UNS32)m->data[4] + (UNS32)m->data[5]*256 + (UNS32)m->data[6]*256*256 + (UNS32)m->data[7]*256*256*256;
                        data[0] = (5 << 5) | SDO_BCS_START_UPLOAD;
					    for (i = 1 ; i < 8 ; i++)
						    data[i] = 0;
                        MSG_WAR(0x3AB6, "SDO. Sending block upload start to node id ", nodeId);
					    sendSDO(d, whoami, CliServNbr, data);
                    }
                }
				else if (d->transfers[line].rxstep == RXSTEP_STARTED) {
					SeqNo = m->data[0] & 0x7F;
					if (m->data[0] & 0x80) {	/* Last segment ? */
					    if(SeqNo == (d->transfers[line].seqno + 1)) {
							d->transfers[line].rxstep = RXSTEP_END;
							d->transfers[line].seqno = SeqNo;
							/* Store the data temporary because we don't know yet how many bytes do not contain data */
							memcpy(d->transfers[line].tmpData, m->data, 8);
						}
						data[0] = (5 << 5) | SDO_BCS_UPLOAD_RESPONSE;
						data[1] = d->transfers[line].seqno;
						data[2] = SDO_BLOCK_SIZE;
						data[3] = data[4] = data[5] = data[6] = data[7] = 0;
						MSG_WAR(0x3AB7, "SDO. Sending block upload response to node id ", nodeId);
						sendSDO(d, whoami, CliServNbr, data);
                        d->transfers[line].seqno = 0;
					}
					else {
					   	if (SeqNo == (d->transfers[line].seqno + 1)) {	
							d->transfers[line].seqno = SeqNo;
							/* Store the data in the transfer structure. */
							err = SDOtoLine(d, line, 7, (*m).data + 1);
							if (err) {
								failedSDO(d, CliServNbr, whoami, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
								return 0xFF;
							}
						}
						if (SeqNo == SDO_BLOCK_SIZE) {
							data[0] = (5 << 5) | SDO_BCS_UPLOAD_RESPONSE;
							data[1] = d->transfers[line].seqno;
							data[2] = SDO_BLOCK_SIZE;
							data[3] = data[4] = data[5] = data[6] = data[7] = 0;
							MSG_WAR(0x3AAE, "SDO. Sending block upload response to node id ", nodeId);
							sendSDO(d, whoami, CliServNbr, data);
                            d->transfers[line].seqno = 0;
						}
					}
				}
				else if (d->transfers[line].rxstep == RXSTEP_END) { /* endphase */
					/* here store remaining bytes in tmpData to line, check size and confirm or abort */
					if ((m->data[0] & 1) != SDO_BSS_END_UPLOAD_RESPONSE) {
			    		MSG_ERR(0x1AAD, "SDO error block upload : Received wrong subcommand from node id ", nodeId);
    					failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
	    				return 0xFF;
					}
					NbBytesNoData = (m->data[0]>>2) & 0x07;
					/* Store the data in the transfer structure. */
					err = SDOtoLine(d, line, 7-NbBytesNoData, d->transfers[line].tmpData + 1);
					if (err) {
						failedSDO(d, CliServNbr, whoami, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
						return 0xFF;
					}
					if(d->transfers[line].objsize){ /* If size was indicated in the initiate request */
						if (d->transfers[line].objsize != d->transfers[line].offset){
			    				MSG_ERR(0x1AAE, "SDO error block download : sizes do not match - from node id ", nodeId);
    							failedSDO(d, CliServNbr, whoami, d->transfers[line].index, d->transfers[line].subIndex, SDOABT_LOCAL_CTRL_ERROR);
	    						return 0xFF;
						}
					}
					data[0] = (5 << 5) | SDO_BCS_END_UPLOAD_REQUEST;
					for (i = 1 ; i < 8 ; i++)
						data[i] = 0;
					MSG_WAR(0x3AAF, "SDO. Sending block upload end request to node id ", nodeId);
					sendSDO(d, whoami, CliServNbr, data);
					MSG_WAR(0x3AAF, "SDO. End of block upload request", 0);
                    StopSDO_TIMER(line)
					d->transfers[line].state = SDO_FINISHED;
				    if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);
				}
			}      /* end if CLIENT */
			break;
		default:
			/* Error : Unknown cs */
			MSG_ERR(0x1AB2, "SDO. Received unknown command specifier : ", cs);
			return 0xFF;

	} /* End switch */
	return 0;
}


/* 通过节点ID获取这是第几个客户端 */
UNS8 GetSDOClientFromNodeId(CO_Data *d, UNS8 nodeId)
{
	UNS8 SDOfound = 0;
	UNS8 CliNbr;
	UNS16 lastIndex;
	UNS16 offset;
	UNS8 nodeIdServer;

	/* 第一个SDO客户端在字典中的下标 */
	offset = d->firstIndex->SDO_CLT;
	/* 最后一个SDO客户端在字典中的下标 */
	lastIndex = d->lastIndex->SDO_CLT;
	/* 判断一下SDO客户端在字典中是否被配置 */
	if(offset == 0) 
	{
		MSG_ERR(0x1AC6, "No SDO client index found for nodeId ", nodeId);
		return 0xFF;
	}
	
	CliNbr = 0;
	
	/* 遍历SDO客户端 */
	while(offset <= lastIndex) 
	{
		/* 如果子索引数小于3个说明配置不完整 */
		if(d->objdict[offset].bSubCount <= 3) 
		{
			MSG_ERR(0x1AC8, "Subindex 3  not found at index ", 0x1280 + CliNbr);
			return 0xFF;
		}
		
		/* 从字典中取出服务器的节点ID */
		nodeIdServer = *((UNS8*)d->objdict[offset].pSubindex[3].pObject);
		MSG_WAR(0x1AD2, "index : ", 0x1280 + CliNbr);
		MSG_WAR(0x1AD3, "nodeIdServer : ", nodeIdServer);

		/* 对比一下是否匹配 */
		if(nodeIdServer == nodeId) 
		{
			SDOfound = 1;
			break;
		}
		offset++;
		CliNbr++;
	}
	
	/* 没找到 */
	if(!SDOfound)
	{
		MSG_WAR(0x1AC9, "SDO No preset client found to communicate with node : ", nodeId);
		return 0xFE;
	}
	
	/* 找到了 */
	MSG_WAR(0x3AD0,"        SDO client defined at index  : ", 0x1280 + CliNbr);
	return CliNbr;
}


/* 下载，即客户端写服务器字典 */
INLINE UNS8 _writeNetworkDict(CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, SDOCallback_t Callback, UNS8 endianize, UNS8 useBlockMode)
{
	UNS8 err;
	UNS8 line;
	UNS8 CliNbr;
	UNS32 j;
	UNS8 i;
	UNS8 buf[8];

	MSG_WAR(0x3AC0, "Send SDO to write in the dictionary of node : ", nodeId);
	MSG_WAR(0x3AC1, "                                   At index : ", index);
	MSG_WAR(0x3AC2, "                                   subIndex : ", subIndex);
	MSG_WAR(0x3AC3, "                                   nb bytes : ", count);

	/* 通过服务器节点id，获取这是在字典中配置的第几个客户端  */
	CliNbr = GetSDOClientFromNodeId(d, nodeId);
	/* 没找到 */
	if(CliNbr >= 0xFE)
		return CliNbr;
	
	/* 获取该客户端正在使用的传输通道 */
	/* 该客户端占用了传输通道并可以使用则返回0x00，否则返回0xFF */
	err = getSDOlineOnUse(d, CliNbr, SDO_CLIENT, &line);
	/* 客户端已经在进行SDO报文 */
	if(!err)
	{
		MSG_ERR(0x1AC4, "SDO error : Communication yet established. with node : ", nodeId);
		return 0xFF;
	}
	
	/* 找到一个空闲的传输通道 */
	err = getSDOfreeLine(d, SDO_CLIENT, &line);
	/* 没找到 */
	if(err)
	{
		MSG_ERR(0x1AC5, "SDO error : No line free, too many SDO in progress. Aborted for node : ", nodeId);
		return (0xFF);
	}
	/* 找到了 */
	else
	{
		MSG_WAR(0x3AE1, "Transmission on line : ", line);
	}
  
	/* 块传输 */
	if(useBlockMode) 
	{
		/* 初始化传输通道，状态置为块下载中 */
		initSDOline(d, line, CliNbr, index, subIndex, SDO_BLOCK_DOWNLOAD_IN_PROGRESS);
		/* 传输字节数 */
	  d->transfers[line].objsize = count;
	}
	/* 域传输 */
	else
	{
		/* 初始化传输通道，状态置为域下载中 */
		initSDOline(d, line, CliNbr, index, subIndex, SDO_DOWNLOAD_IN_PROGRESS);
	}
	
	/* 传输字节数 */
	d->transfers[line].count = count;
	/* 传输数据类型 */
	d->transfers[line].dataType = dataType;
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	{
		UNS8* lineData = d->transfers[line].data;
		if (count > SDO_MAX_LENGTH_TRANSFER)
		{
			d->transfers[line].dynamicData = (UNS8*) malloc(count);
			d->transfers[line].dynamicDataSize = count;
			if (d->transfers[line].dynamicData == NULL)
			{
				MSG_ERR(0x1AC9, "SDO. Error. Could not allocate enough bytes : ", count);
				return 0xFE;
			}
			lineData = d->transfers[line].dynamicData;
		}
#endif
		/* 把所有数据拷贝到传输通道缓冲区 */
		for(j = 0; j < count; j++) 
		{
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	#ifdef CANOPEN_BIG_ENDIAN
			if (dataType == 0 && endianize)
				lineData[count - 1 - j] = ((char *)data)[j];
			else
				lineData[j] = ((char *)data)[j];
	#else
			lineData[j] = ((char *)data)[j];
	#endif
		}
#else
	#ifdef CANOPEN_BIG_ENDIAN
		if (dataType == 0 && endianize)
			d->transfers[line].data[count - 1 - j] = ((char *)data)[j];
		else /* String of bytes. */
			d->transfers[line].data[j] = ((char *)data)[j];
	#else
		d->transfers[line].data[j] = ((char *)data)[j];
	#endif
#endif
	}
    
	/* 块传输 */
	if(useBlockMode) 
	{
		/* CCS = 6 , CC = 0 , S = 1 , CS = 0 */
		buf[0] = (6 << 5) | (1 << 1);
		/* 字节数 */
		for(i = 0; i < 4; i++)
		{
			buf[i + 4] = (UNS8)((count >> (i << 3)));
		}
  }
	/* 域传输 */
  else
	{
		/* 快速传输 */
		if(count <= 4) 
		{
			/* e=1 s=1 bit2-3为无意义字节数 */
			buf[0] = (UNS8)((1 << 5) | ((4 - count) << 2) | 3);
			/* 数据 */
			for(i = 4; i < 8; i++)
			{
				buf[i] = d->transfers[line].data[i - 4];
			}
			d->transfers[line].offset = count;
		}
		/* 正常传输 */
		else 
		{
			/* e=0 s=1 */
			buf[0] = (1 << 5) | 1;
			/* 域传输数据长度 */
			for(i = 0; i < 4; i++)
			{
				buf[i+4] = (UNS8)((count >> (i << 3)));
			}
		}
  }
	
	/* 索引，子索引 */
	buf[1] = index & 0xFF;
	buf[2] = (index >> 8) & 0xFF;
	buf[3] = subIndex;

	/* 写完之后会调用的回调函数 */
	d->transfers[line].Callback = Callback;

	/* 发送SDO启动域下载报文 */
	err = sendSDO(d, SDO_CLIENT, CliNbr, buf);
	if(err) 
	{
		MSG_ERR(0x1AD1, "SDO. Error while sending SDO to node : ", nodeId);
		resetSDOline(d, line);
		return 0xFF;
	}
	
	return 0;
}

/* 不带回调函数且小端序的下载 */
UNS8 writeNetworkDict(CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, UNS8 useBlockMode)
{
	return _writeNetworkDict(d, nodeId, index, subIndex, count, dataType, data, NULL, 1, useBlockMode);
}

/* 带回到函数且小端序的下载 */
UNS8 writeNetworkDictCallBack (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, SDOCallback_t Callback, UNS8 useBlockMode)
{
	return _writeNetworkDict(d, nodeId, index, subIndex, count, dataType, data, Callback, 1, useBlockMode);
}

/* 下载，但是没有在字典中饭初始化该服务器的话则初始化一下，再下载 */
UNS8 writeNetworkDictCallBackAI(CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, SDOCallback_t Callback, UNS8 endianize, UNS8 useBlockMode)
{
	UNS8 ret;
	UNS16 lastIndex;
	UNS16 offset;
	UNS8 nodeIdServer;

	/* 下载 */
	ret = _writeNetworkDict(d, nodeId, index, subIndex, count, dataType, data, Callback, endianize, useBlockMode);
	/* 没找到该客户端 */
	if(ret == 0xFE)
	{
		/* 检查是否配置客户端 */
		offset = d->firstIndex->SDO_CLT;
		lastIndex = d->lastIndex->SDO_CLT;
		if(offset == 0)
		{
			MSG_ERR(0x1AC6, "writeNetworkDict : No SDO client index found", 0);
			return 0xFF;
		}
		
		/* 遍历所有客户端 */
		while(offset <= lastIndex)
		{
			/* 检查客户端是否配置完整 */
			if(d->objdict[offset].bSubCount <= 3)
			{
				MSG_ERR(0x1AC8, "Subindex 3  not found at index ", 0x1280 + i);
				return 0xFF;
			}
			/* 取出服务器节点ID */
			nodeIdServer = *(UNS8*)d->objdict[offset].pSubindex[3].pObject;
			/* 该服务器节点ID没配置的话，帮其初始化一下，然后再下载 */
			if(nodeIdServer == 0)
			{
				*(UNS32*)d->objdict[offset].pSubindex[1].pObject = (UNS32)(0x600 + nodeId);
				*(UNS32*)d->objdict[offset].pSubindex[2].pObject = (UNS32)(0x580 + nodeId);
				*(UNS8*) d->objdict[offset].pSubindex[3].pObject = nodeId;
				return _writeNetworkDict (d, nodeId, index, subIndex, count, dataType, data, Callback, endianize, useBlockMode);
			}
			offset++;
		}
		return 0xFF;
	}
	else if(ret == 0)
	{
		return 0;
	}
	else
	{
		return 0xFF;
	}
}

/* 上传，即客户端读服务器字典 */
INLINE UNS8 _readNetworkDict(CO_Data *d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, SDOCallback_t Callback, UNS8 useBlockMode)
{
	UNS8 err;
	UNS8 i;
	UNS8 CliNbr;
	UNS8 line;
	UNS8 data[8];

	MSG_WAR(0x3AD5, "Send SDO to read in the dictionary of node : ", nodeId);
	MSG_WAR(0x3AD6, "                                  At index : ", index);
	MSG_WAR(0x3AD7, "                                  subIndex : ", subIndex);

	/* 通过服务器节点id，获取这是在字典中配置的第几个客户端  */
	CliNbr = GetSDOClientFromNodeId(d, nodeId);
	if(CliNbr >= 0xFE)
		return CliNbr;

	/* 获取该客户端正在使用的传输通道 */
	/* 该客户端占用了传输通道并可以使用则返回0x00，否则返回0xFF */
	err = getSDOlineOnUse(d, CliNbr, SDO_CLIENT, &line);
	if(!err) 
	{
		MSG_ERR(0x1AD8, "SDO error : Communication yet established. with node : ", nodeId);
		return 0xFF;
	}
	
	/* 找到一个空闲的传输通道 */
	err = getSDOfreeLine(d, SDO_CLIENT, &line);
	if(err) 
	{
		MSG_ERR(0x1AD9, "SDO error : No line free, too many SDO in progress. Aborted for node : ", nodeId);
		return (0xFF);
	}
	else
		MSG_WAR(0x3AE0, "Transmission on line : ", line);

	if(useBlockMode) 
	{
		initSDOline(d, line, CliNbr, index, subIndex, SDO_BLOCK_UPLOAD_IN_PROGRESS);
		/* Send the SDO to the server. Initiate block upload, cs=0. */
		d->transfers[line].dataType = dataType;
		data[0] = (5 << 5) | SDO_BCS_INITIATE_UPLOAD_REQUEST;
		data[1] = index & 0xFF;        /* LSB */
		data[2] = (index >> 8) & 0xFF; /* MSB */
		data[3] = subIndex;
		data[4] = SDO_BLOCK_SIZE;
		for(i = 5 ; i < 8 ; i++)
			data[i] = 0;
	}
	else 
	{
		/* 初始化传输通道，状态置为域上传中 */
		initSDOline(d, line, CliNbr, index, subIndex, SDO_UPLOAD_IN_PROGRESS);
		/* 传输数据类型 */
		d->transfers[line].dataType = dataType;
		/* 构建数据包 */
		data[0] = (2 << 5);
		data[1] = index & 0xFF;        /* LSB */
		data[2] = (index >> 8) & 0xFF; /* MSB */
		data[3] = subIndex;
		for (i = 4 ; i < 8 ; i++)
			data[i] = 0;
	}
	/* 读完调用回调函数 */
	d->transfers[line].Callback = Callback;
	
	/* 发送SDO数据包 */
	err = sendSDO(d, SDO_CLIENT, CliNbr, data);
	if(err) 
	{
		MSG_ERR(0x1AE5, "SDO. Error while sending SDO to node : ", nodeId);
		resetSDOline(d, line);
		return 0xFF;
	}
	return 0;
}

/* 不带回调函数的读服务器字典 */
UNS8 readNetworkDict (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, UNS8 useBlockMode)
{
	return _readNetworkDict (d, nodeId, index, subIndex, dataType, NULL, useBlockMode);
}

/* 带回调函数的读服务器字典 */
UNS8 readNetworkDictCallback (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, SDOCallback_t Callback, UNS8 useBlockMode)
{
	return _readNetworkDict (d, nodeId, index, subIndex, dataType, Callback, useBlockMode);
}

/* 读服务器字典，如果因为服务器节点号没有配置，则重新配置并读字典 */
UNS8 readNetworkDictCallbackAI(CO_Data *d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, SDOCallback_t Callback, UNS8 useBlockMode)
{
	UNS8 ret;
	UNS16 lastIndex;
	UNS16 offset;
	UNS8 nodeIdServer;

	/* 读服务器字典。如果由于没有配置字典中节点ID导致失败，则重新配置字典，并读取服务器字典 */
	ret = _readNetworkDict(d, nodeId, index, subIndex, dataType, Callback, useBlockMode);
	if(ret == 0xFE)
	{
		offset = d->firstIndex->SDO_CLT;
		lastIndex = d->lastIndex->SDO_CLT;
		if (offset == 0)
		{
			MSG_ERR(0x1AC6, "writeNetworkDict : No SDO client index found", 0);
			return 0xFF;
		}
		while (offset <= lastIndex)
		{
			if (d->objdict[offset].bSubCount <= 3)
			{
				MSG_ERR(0x1AC8, "Subindex 3  not found at index ", 0x1280 + i);
				return 0xFF;
			}
			nodeIdServer = *(UNS8*)d->objdict[offset].pSubindex[3].pObject;
			if(nodeIdServer == 0)
			{
				*(UNS32*)d->objdict[offset].pSubindex[1].pObject = (UNS32)(0x600 + nodeId);
				*(UNS32*)d->objdict[offset].pSubindex[2].pObject = (UNS32)(0x580 + nodeId);
				*(UNS8*) d->objdict[offset].pSubindex[3].pObject = nodeId;
				return _readNetworkDict(d, nodeId, index, subIndex, dataType, Callback, useBlockMode);
			}
			offset++;
		}
		return 0xFF;
	}
	else if(ret == 0)
	{
		return 0;
	}
	else
	{
		return 0xFF;
	}
}

/* 获取读服务器字典得到的结果 */
UNS8 getReadResultNetworkDict(CO_Data *d, UNS8 nodeId, void *data, UNS32 *size, UNS32 *abortCode)
{
	UNS32 i;
	UNS8 err;
	UNS8 CliNbr;
	UNS8 line;
	*abortCode = 0;

	/* 通过服务器节点id，获取这是在字典中配置的第几个客户端  */
	CliNbr = GetSDOClientFromNodeId(d, nodeId);
	if(CliNbr >= 0xFE) 
	{
		*size = 0;
		return SDO_ABORTED_INTERNAL;
	}

	/* 获取该客户端正在使用的传输通道 */
	/* 该客户端占用了传输通道并可以使用则返回0x00，否则返回0xFF */
	err = getSDOlineOnUse(d, CliNbr, SDO_CLIENT, &line);
	if (err) 
	{
		MSG_ERR(0x1AF0, "SDO error : No line found for communication with node : ", nodeId);
		*size = 0;
    return SDO_ABORTED_INTERNAL;
	}

	/* 如果产生SDO中止，则返回错误码 */
	if(d->transfers[line].state != SDO_FINISHED) 
	{
		if((d->transfers[line].state == SDO_ABORTED_RCV) || (d->transfers[line].state == SDO_ABORTED_INTERNAL)) 
		{
			*abortCode = d->transfers[line].abortCode;
			*size = 0;
		}
		return d->transfers[line].state;
	}

	/* 接收到的字节数 */
	if(d->transfers[line].count == 0)
		d->transfers[line].count = d->transfers[line].offset;

	/* 检查提供的空间够不够大 */
	if(*size < d->transfers[line].count) 
	{
		*size = 0;
		return SDO_PROVIDED_BUFFER_TOO_SMALL;
	}

	/* 返回接收到的字节数 */
	*size = d->transfers[line].count;

#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
	{
		UNS8 *lineData = d->transfers[line].data;

		if(d->transfers[line].dynamicData && d->transfers[line].dynamicDataSize)
		{
			lineData = d->transfers[line].dynamicData;
		}
		for( i = 0; i < *size; i++) 
		{
	#ifdef CANOPEN_BIG_ENDIAN
			if(d->transfers[line].dataType != visible_string)
				((char *)data)[*size - 1 - i] = lineData[i];
			else
				((char *)data)[i] = lineData[i];
	#else
			((char *)data)[i] = lineData[i];
	#endif
		}
	}
#else
	/* 将数据拷贝出来 */
	for(i = 0; i < *size; i++) 
	{
	#ifdef CANOPEN_BIG_ENDIAN
		if(d->transfers[line].dataType != visible_string)
			((char *)data)[*size - 1 - i] = d->transfers[line].data[i];
		else
			((char *)data)[i] = d->transfers[line].data[i];
	#else
		((char *)data)[i] = d->transfers[line].data[i];
#endif
	}
#endif
	/* 复位SDO传输通道 */
  resetSDOline(d, line);
	
	return SDO_FINISHED;
}

/* 返回写字典的结构，成功还是失败 */
UNS8 getWriteResultNetworkDict(CO_Data *d, UNS8 nodeId, UNS32 *abortCode)
{
	UNS8 line = 0;
	UNS8 err;
	UNS8 CliNbr;
	* abortCode = 0;
	
	/* 通过服务器节点id，获取这是在字典中配置的第几个客户端  */
	CliNbr = GetSDOClientFromNodeId(d, nodeId);
	if(CliNbr >= 0xFE)
		return SDO_ABORTED_INTERNAL;

	/* 获取该客户端正在使用的传输通道 */
	/* 该客户端占用了传输通道并可以使用则返回0x00，否则返回0xFF */
	err = getSDOlineOnUse(d, CliNbr, SDO_CLIENT, &line);
	if(err) 
	{
		MSG_ERR(0x1AF1, "SDO error : No line found for communication with node : ", nodeId);
		return SDO_ABORTED_INTERNAL;
	}
	
	*abortCode = d->transfers[line].abortCode;
  
	if(d->transfers[line].state != SDO_FINISHED)
		return d->transfers[line].state;
  
	resetSDOline(d, line);
	
	return SDO_FINISHED;
}
