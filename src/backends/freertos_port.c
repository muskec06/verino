// The kernel's port for this core, only in projects that use verino_rtos.h. Apache-2.0 (this file).
#include "rtos_kernel.h"
#if VR_RTOS_KERNEL
#include "../third_party/freertos/FreeRTOS.h"
#include "../third_party/freertos/task.h"
#if defined(__ARM_ARCH_6M__)
#include "../third_party/freertos/port_cm0.c.inc"
#elif defined(__ARM_ARCH_7M__)
#include "../third_party/freertos/port_cm3.c.inc"
#elif defined(VR_CORTEX_M7)
#include "../third_party/freertos/port_cm7.c.inc"
#else
#include "../third_party/freertos/port_cm4f.c.inc"
#endif
#endif
