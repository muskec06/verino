// Stand-in for tools/ioc.py output of a .ioc with FreeRTOS enabled: same tables as ../ioc,
// HAL tick on a timer (FreeRTOS owns SysTick), mutexes on.
#pragma once
#define VR_IOC_FREERTOS 1
#define VR_IOC_TIMEBASE_SYSTICK 0
#include "../ioc/verino_ioc.h"
