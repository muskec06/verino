// VR_RTOS_KERNEL: 1 when this build has Verino's own FreeRTOS copy (src/third_party/freertos). Apache-2.0.
// tools/verino_pre.py writes vr_rtos.h: 1 when a source file of the project includes verino_rtos.h, or with custom_verino_rtos = yes.
#pragma once
#if ((defined(USE_HAL_DRIVER) && !defined(VR_MODE_IOC)) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21)) && defined(__has_include)
#if __has_include("vr_rtos.h")
#include "vr_rtos.h"
#endif
#endif
#ifndef VR_RTOS_KERNEL
#define VR_RTOS_KERNEL 0
#endif
