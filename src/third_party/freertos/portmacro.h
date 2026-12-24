/* Verino: picks the kernel port of the core this file is compiled for. Apache-2.0. */
#if defined(__ARM_ARCH_6M__)
#include "portmacro_cm0.h"
#elif defined(__ARM_ARCH_7M__)
#include "portmacro_cm3.h"
#elif defined(__ARM_ARCH_7EM__) && defined(VR_CORTEX_M7)
#include "portmacro_cm7.h"
#elif defined(__ARM_ARCH_7EM__) && defined(__ARM_FP)
#include "portmacro_cm4f.h"
#else
#error "Verino's FreeRTOS copy has ports for the Cortex-M0(+), M3, M4F and M7"
#endif
