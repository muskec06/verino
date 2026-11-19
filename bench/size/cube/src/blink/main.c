// Size benchmark baseline: LED blink on PC13 with the ST HAL, 100 MHz from the 25 MHz crystal.
#include "stm32f4xx_hal.h"
void SysTick_Handler(void){ HAL_IncTick(); }
static void clock_100mhz(void){
  RCC_OscInitTypeDef o = {0}; RCC_ClkInitTypeDef c = {0};
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  o.OscillatorType = RCC_OSCILLATORTYPE_HSE; o.HSEState = RCC_HSE_ON;
  o.PLL.PLLState = RCC_PLL_ON; o.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  o.PLL.PLLM = 25; o.PLL.PLLN = 200; o.PLL.PLLP = RCC_PLLP_DIV2; o.PLL.PLLQ = 4;
  HAL_RCC_OscConfig(&o);
  c.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  c.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK; c.AHBCLKDivider = RCC_SYSCLK_DIV1;
  c.APB1CLKDivider = RCC_HCLK_DIV2; c.APB2CLKDivider = RCC_HCLK_DIV1;
  HAL_RCC_ClockConfig(&c, FLASH_LATENCY_3);
}
int main(void){
  HAL_Init(); clock_100mhz();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  GPIO_InitTypeDef g = {0}; g.Pin = GPIO_PIN_13; g.Mode = GPIO_MODE_OUTPUT_PP;
  HAL_GPIO_Init(GPIOC, &g);
  for(;;){ HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13); HAL_Delay(500); }
}
