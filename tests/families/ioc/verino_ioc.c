// Stand-in for CubeMX output + tools/ioc.py tables: build check only, handles stay uninitialised.
#include "verino_ioc.h"
I2C_HandleTypeDef hi2c1;
SPI_HandleTypeDef hspi1;
UART_HandleTypeDef huart2;
I2C_HandleTypeDef* const vr_ioc_i2c[VR_IOC_I2C_MAX] = {[1] = &hi2c1};
SPI_HandleTypeDef* const vr_ioc_spi[VR_IOC_SPI_MAX] = {[1] = &hspi1};
UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX] = {[2] = &huart2};
UART_HandleTypeDef* const vr_ioc_log_uart = &huart2;

void vr_app_main(void);
void SysTick_Handler(void) { HAL_IncTick(); }
int main(void) {
  HAL_Init();
  vr_app_main();
}
