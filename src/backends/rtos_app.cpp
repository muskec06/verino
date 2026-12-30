// What Verino's FreeRTOS copy asks of a backend, shared by STM32, i.MX RT, nRF52 and NuMicro. Apache-2.0.
#include "rtos_kernel.h"
#if VR_RTOS_KERNEL
#include "verino.h"
#include "../third_party/freertos/FreeRTOS.h"
#include "../third_party/freertos/task.h"

#ifndef VR_APP_STACK
#define VR_APP_STACK 4096   // bytes; -DVR_APP_STACK=n in build_flags
#endif

extern "C" void vPortSetupTimerInterrupt(void) {}   // the backend's 1 kHz tick, which runs already, calls xPortSysTickHandler()
extern "C" void vApplicationIdleHook(void) { __asm volatile("wfi"); }
extern "C" void vApplicationGetIdleTaskMemory(StaticTask_t** tcb, StackType_t** stack, uint32_t* words) {
  static StaticTask_t t;
  static StackType_t s[configMINIMAL_STACK_SIZE];
  *tcb = &t; *stack = s; *words = configMINIMAL_STACK_SIZE;
}
extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char* name) { verino::log::fatal("task %s: stack overflow", name); }
extern "C" void vr_rtos_assert(const char* file, int line) {
  taskDISABLE_INTERRUPTS();
  verino::log::fatal("FreeRTOS assert, %s:%d", file, line);
}

namespace verino::detail {
void rtos_locks_create();   // the backend's log and ADC locks; its buses create theirs in begin()

void run_as_task(void (*app)()) {
  static StaticTask_t tcb;
  static StackType_t stack[VR_APP_STACK / sizeof(StackType_t)];
  static void (*entry)() = app;
  rtos_locks_create();
  xTaskCreateStatic([](void*) { entry(); for (;;) delay_ms(1000); }, "app", VR_APP_STACK / sizeof(StackType_t), nullptr, 1, stack, &tcb);
  vTaskStartScheduler();
  for (;;) {}
}
}  // namespace verino::detail
#endif
