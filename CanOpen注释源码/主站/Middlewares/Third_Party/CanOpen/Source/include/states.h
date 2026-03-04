#ifndef __states_h__
#define __states_h__
#include <applicfg.h>

/* 节点状态枚举体 */
enum enum_nodeState 
{
  Initialisation  = 0x00, 	/* 初始化状态 */
  Disconnected    = 0x01,		/* 掉线状态(主站维持一张从站状态表) */
  Connecting      = 0x02,		/* 在线状态(主站维持一张从站状态表) */
  Preparing       = 0x02,		/* 准备状态 */
  Stopped         = 0x04,		/* 停止状态 */
  Operational     = 0x05,		/* 运行状态 */
  Pre_operational = 0x7F,		/* 预运行状态 */
  Unknown_state   = 0x0F		/* 未知状态 */
};

typedef enum enum_nodeState e_nodeState;

/* 报文使能或使能标志，1表示使能 0表示失能 */
typedef struct
{
	INTEGER8 csBoot_Up;		/* 引导报文(LifeGuard的一种) */
	INTEGER8 csSDO;				/* SDO报文 */
	INTEGER8 csEmergency;	/* 紧急报文 */
	INTEGER8 csSYNC;			/* 同步报文 */
	INTEGER8 csLifeGuard;	/* 心跳/节电保护报文 */
	INTEGER8 csPDO;				/* PDO报文 */
	INTEGER8 csLSS;				/* LSS报文 */
}s_state_communication;

/* 钩子函数 */
typedef void (*initialisation_t)(CO_Data *);
typedef void (*preOperational_t)(CO_Data *);
typedef void (*operational_t)(CO_Data *);
typedef void (*stopped_t)(CO_Data *);

/* 初始化状态钩子函数 */
void _initialisation(CO_Data *d);

/* 预运行状态钩子函数 */
void _preOperational(CO_Data *d);

/* 运行状态钩子函数 */
void _operational(CO_Data *d);

/* 停止状态钩子函数 */
void _stopped(CO_Data *d);

#include "data.h"

/* 报文处理函数 */
void canDispatch(CO_Data *d, Message *m);

/* 获取节点当前状态 */
e_nodeState getState(CO_Data *d);

/* 设置节点状态 */
UNS8 setState(CO_Data *d, e_nodeState newState);

/* 获取节点ID */
UNS8 getNodeId(CO_Data *d);

/* 设置节点ID */
void setNodeId(CO_Data *d, UNS8 nodeId);

/* 初始化预运行模式 */
void initPreOperationalMode(CO_Data *d);

#endif
