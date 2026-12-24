/* Verino's configuration of its FreeRTOS copy (boards without an SDK that brings one). Apache-2.0.
   Static memory only: no heap, xTaskCreate() and friends do not exist, the ...Static() variants do.
   Every value with #ifndef can be set with -D in build_flags. */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H
#include "../../backends/rtos_kernel.h"

#if !defined(__ASSEMBLER__)
#include <stdint.h>
extern uint32_t SystemCoreClock;
void vr_rtos_assert(const char* file, int line);
#endif

#define configCPU_CLOCK_HZ                      SystemCoreClock
#define configTICK_RATE_HZ                      ((TickType_t)1000)   /* one SysTick for HAL_GetTick() and the kernel */
#ifndef configMAX_PRIORITIES
#define configMAX_PRIORITIES                    25                   /* as ESP-IDF: a task keeps its priority there and here */
#endif
#ifndef configMINIMAL_STACK_SIZE
#define configMINIMAL_STACK_SIZE                128                  /* words: the idle task */
#endif
#define configMAX_TASK_NAME_LEN                 16
#define configUSE_16_BIT_TICKS                  0
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configUSE_TICKLESS_IDLE                 0

#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configUSE_IDLE_HOOK                     1                    /* WFI */
#define configUSE_TICK_HOOK                     0
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_NEWLIB_REENTRANT              0

#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_TASK_NOTIFICATIONS            1
#define configQUEUE_REGISTRY_SIZE               0
#define configUSE_TIMERS                        0                    /* vr::Timer and vr::Every do that */
#define configUSE_CO_ROUTINES                   0
#define configUSE_TRACE_FACILITY                0

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1

/* Interrupts that call the kernel must not be more urgent than VR_RTOS_MAX_SYSCALL; the more urgent ones are never held back by the kernel.
   Verino's callbacks run at 5 and 6 on STM32, at 2 and 6 on i.MX RT, at 1 to 4 on nRF52 (3 priority bits; the kernel's tick is at 1).
   The Cortex-M0 has no such mask: its critical sections stop every interrupt. */
#if defined(VR_BACKEND_NRF52)
#define VR_NVIC_PRIO_BITS                       3
#define VR_RTOS_MAX_SYSCALL                     1
#elif defined(VR_BACKEND_MCUX)
#define VR_NVIC_PRIO_BITS                       4
#define VR_RTOS_MAX_SYSCALL                     2
#else
#define VR_NVIC_PRIO_BITS                       4
#define VR_RTOS_MAX_SYSCALL                     5
#endif
#define configPRIO_BITS                         VR_NVIC_PRIO_BITS
#define configKERNEL_INTERRUPT_PRIORITY         (((1 << VR_NVIC_PRIO_BITS) - 1) << (8 - VR_NVIC_PRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (VR_RTOS_MAX_SYSCALL << (8 - VR_NVIC_PRIO_BITS))

#define configASSERT(x)                         do { if (!(x)) vr_rtos_assert(__FILE__, __LINE__); } while (0)

#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler

#endif
