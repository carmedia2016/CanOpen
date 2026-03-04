#ifndef __sdo_h__
#define __sdo_h__

struct struct_s_transfer;

#include "timer.h"

typedef enum 
{
	RXSTEP_INIT, 
	RXSTEP_STARTED, RXSTEP_END 
}rxStep_t;

typedef void (*SDOCallback_t)(CO_Data* d, UNS8 nodeId);

/* SDO传输通道 */
struct struct_s_transfer 
{
  UNS8					CliServNbr;											/* 第几个服务器/客户端 */
  UNS8					whoami;													/* 节点自身属性服务器/客户端 */
  UNS8					state;													/* sdo传输通道状态 */
  UNS8					toggle;													/* 同步位 */
  UNS32					abortCode;											/* 中止码 */
  UNS16					index;													/* 索引 */
  UNS8					subIndex;												/* 子索引 */
  UNS32					count;													/* 接收或发送的字节数 */
  UNS32					offset;													/* 字节偏移量 */
  UNS8					data[SDO_MAX_LENGTH_TRANSFER];	/* 数据缓冲区 */
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
  UNS8					*dynamicData;
  UNS32					dynamicDataSize;
#endif
  UNS8					peerCRCsupport;
  UNS8					blksize;
  UNS8					ackseq;
  UNS32					objsize;
  UNS8					lastblockoffset;
  UNS8					seqno; 
  UNS8					endfield;
  rxStep_t			rxstep;
  UNS8					tmpData[8];
  UNS8					dataType;
  TIMER_HANDLE	timer;
  SDOCallback_t Callback;
};
typedef struct struct_s_transfer s_transfer;


#include "data.h"

/* SDO超时回调函数 */
void SDOTimeoutAlarm(CO_Data* d, UNS32 id);

/* 复位所有SDO传输通道 */
void resetSDO(CO_Data *d);

/* 将数据从SDO传输通道缓冲区中存储到字典中去 */
UNS32 SDOlineToObjdict(CO_Data *d, UNS8 line);

/* 将字典中的数据放到SDO传输通道数据缓冲区 */
UNS32 objdictToSDOline(CO_Data *d, UNS8 line);

/* SDO传输通道的缓冲区中的数据存到DATA中 */
UNS8 lineToSDO(CO_Data *d, UNS8 line, UNS32 nbBytes, UNS8 *data);

/* 将data中的数据存储到SDO通道数据缓冲区中 */
UNS8 SDOtoLine(CO_Data *d, UNS8 line, UNS32 nbBytes, UNS8 *data);

/* SDO传输通道发生失败 */
UNS8 failedSDO (CO_Data* d, UNS8 CliServNbr, UNS8 whoami, UNS16 index, UNS8 subIndex, UNS32 abortCode);

/* 复位该SDO传输通道 */
void resetSDOline (CO_Data* d, UNS8 line);

/* 初始化该SDO传输通道 */
UNS8 initSDOline (CO_Data* d, UNS8 line, UNS8 CliServNbr, UNS16 index, UNS8 subIndex, UNS8 state);

/* 获取空闲传输通道 */
UNS8 getSDOfreeLine (CO_Data* d, UNS8 whoami, UNS8 *line);

/* 获取该服务器/客户端正在使用的传输通道 */
UNS8 getSDOlineOnUse (CO_Data* d, UNS8 CliServNbr, UNS8 whoami, UNS8 *line);

/* 关闭之前获取传输通道 */
UNS8 getSDOlineToClose (CO_Data* d, UNS8 CliServNbr, UNS8 whoami, UNS8 *line);

/* 关闭SDO传输通道 */
UNS8 closeSDOtransfer (CO_Data* d, UNS8 CliServNbr, UNS8 whoami);

/* 获取SDO传输通道字节数 */
UNS8 getSDOlineRestBytes (CO_Data* d, UNS8 line, UNS32 * nbBytes);

/* 设置SDO传输通道剩余字节数 */
UNS8 setSDOlineRestBytes (CO_Data* d, UNS8 line, UNS32 nbBytes);

/* 发送SDO报文 */
UNS8 sendSDO (CO_Data* d, UNS8 whoami, UNS8 CliServNbr, UNS8 *pData);

/* 发送SDO中止报文 */
UNS8 sendSDOabort (CO_Data* d, UNS8 whoami, UNS8 CliServNbr, UNS16 index, UNS8 subIndex, UNS32 abortCode);

/* 处理SDO报文 */
UNS8 proceedSDO (CO_Data* d, Message *m);

/* 不带回调函数的写字典 */
UNS8 writeNetworkDict (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, UNS8 useBlockMode);

/* 带回调函数的写字典 */
UNS8 writeNetworkDictCallBack (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, SDOCallback_t Callback, UNS8 useBlockMode);

/* 写服务器字典，如果没有配置服务器节点ID，则配置并写字典 */
UNS8 writeNetworkDictCallBackAI (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS32 count, UNS8 dataType, void *data, SDOCallback_t Callback, UNS8 endianize, UNS8 useBlockMode);

/* 不带回调函数的读字典 */
UNS8 readNetworkDict (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, UNS8 useBlockMode);

/* 带回调函数的读字典 */
UNS8 readNetworkDictCallback (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, SDOCallback_t Callback, UNS8 useBlockMode);

/* 读服务器字典，如果因为服务器节点号没有配置，则重新配置并读字典 */
UNS8 readNetworkDictCallbackAI (CO_Data* d, UNS8 nodeId, UNS16 index, UNS8 subIndex, UNS8 dataType, SDOCallback_t Callback, UNS8 useBlockMode);

/* 获取读服务器字典返回的结果，其中既为输入也为输出，输入表示缓冲区大小，输出表示接收字节大小 */
UNS8 getReadResultNetworkDict (CO_Data* d, UNS8 nodeId, void *data, UNS32 *size, UNS32 *abortCode);

/* 返回写服务器字典的结果，成功还是失败 */
UNS8 getWriteResultNetworkDict (CO_Data* d, UNS8 nodeId, UNS32 * abortCode);

#endif
