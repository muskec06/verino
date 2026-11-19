// Stand-in for CubeMX main.c with FreeRTOS: the Verino app runs in the default task, where
// tools/ioc.py puts the call (USER CODE 5). Build and link check only.
#include "verino_ioc.h"
#include "FreeRTOS.h"
#include "task.h"

void vr_app_main(void);
void vApplicationTickHook(void) { HAL_IncTick(); }

static StaticTask_t idle_tcb, app_tcb;
static StackType_t idle_stack[configMINIMAL_STACK_SIZE], app_stack[1024];
void vApplicationGetIdleTaskMemory(StaticTask_t** tcb, StackType_t** stack, uint32_t* size) {
  *tcb = &idle_tcb;
  *stack = idle_stack;
  *size = configMINIMAL_STACK_SIZE;
}

static void StartDefaultTask(void* argument) {
  (void)argument;
  /* USER CODE BEGIN 5 */
  vr_app_main();
  /* USER CODE END 5 */
}

int main(void) {
  HAL_Init();
  xTaskCreateStatic(StartDefaultTask, "defaultTask", 1024, NULL, 3, app_stack, &app_tcb);
  vTaskStartScheduler();
  for (;;) {}
}
