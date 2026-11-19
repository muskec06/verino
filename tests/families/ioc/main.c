// Stand-in for CubeMX main.c without an RTOS: build check only.
#include "verino_ioc.h"
void vr_app_main(void);
void SysTick_Handler(void) { HAL_IncTick(); }
int main(void) {
  HAL_Init();
  vr_app_main();
}
