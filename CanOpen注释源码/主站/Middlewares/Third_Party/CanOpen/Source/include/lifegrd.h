#ifndef __lifegrd_h__
#define __lifegrd_h__
#include <applicfg.h>

typedef void (*heartbeatError_t)(CO_Data*, UNS8);
void _heartbeatError(CO_Data* d, UNS8 heartbeatID);

typedef void (*post_SlaveBootup_t)(CO_Data*, UNS8);
void _post_SlaveBootup(CO_Data* d, UNS8 SlaveID);

typedef void (*post_SlaveStateChange_t)(CO_Data*, UNS8, e_nodeState);
void _post_SlaveStateChange(CO_Data* d, UNS8 nodeId, e_nodeState newNodeState);

typedef void (*nodeguardError_t)(CO_Data*, UNS8);
void _nodeguardError(CO_Data* d, UNS8 id);

#include "data.h"

/* 初始化节点保护报文 */
void nodeguardInit(CO_Data* d);

/* 节点保护报文停止 */
void nodeguardStop(CO_Data* d);

/* 初始化心跳/节点保护报文 */
void lifeGuardInit(CO_Data* d);

/* 停止心跳/节点保护报文 */
void lifeGuardStop(CO_Data* d);

/* 获取该节点的运行状态 */
e_nodeState getNodeState (CO_Data* d, UNS8 nodeId);

/* 初始化心跳报文 */
void heartbeatInit(CO_Data* d);

/* 心跳报文停止 */
void heartbeatStop(CO_Data* d);

/* 处理心跳/节点保护报文 */
void proceedNODE_GUARD (CO_Data* d, Message* m);


#endif
