#ifndef __USER_SYSTEM_H_
#define __USER_SYSTEM_H_
#include "stm32f1xx_hal.h"
#include "can.h"
#include "iwdg.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "user_master_objdict.h"

#include "user_usart.h"
#include "user_can.h"

/* Ö÷Ïß³Ì */
void main_thread(void);

#endif
