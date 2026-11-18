// Stand-in for the tools/ioc.py output (task A-05): handle tables indexed by peripheral number.
#include "verino_ioc.h"
extern I2C_HandleTypeDef hi2c1;
extern UART_HandleTypeDef huart1;
I2C_HandleTypeDef* const vr_ioc_i2c[VR_IOC_I2C_MAX] = {[1] = &hi2c1};
#if defined(HAL_SPI_MODULE_ENABLED)
SPI_HandleTypeDef* const vr_ioc_spi[VR_IOC_SPI_MAX] = {0};
#endif
UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX] = {[1] = &huart1};
UART_HandleTypeDef* const vr_ioc_log_uart = &huart1;
