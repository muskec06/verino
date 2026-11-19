// Stand-in for CubeMX output + tools/ioc.py tables: build check only, handles stay uninitialised.
#include "verino_ioc.h"
I2C_HandleTypeDef hi2c1;
SPI_HandleTypeDef hspi1;
UART_HandleTypeDef huart2;
I2C_HandleTypeDef* const vr_ioc_i2c[VR_IOC_I2C_MAX] = {[1] = &hi2c1};
SPI_HandleTypeDef* const vr_ioc_spi[VR_IOC_SPI_MAX] = {[1] = &hspi1};
UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX] = {[2] = &huart2};
UART_HandleTypeDef* const vr_ioc_log_uart = &huart2;
ADC_HandleTypeDef hadc1;
ADC_HandleTypeDef* const vr_ioc_adc[VR_IOC_ADC_MAX] = {[1] = &hadc1};
const VrIocAdcPin vr_ioc_adc_pins[] = {{0, 1, 0}};   // PA0 = ADC1 IN0 (IN5 on L4; a build check only)
const unsigned vr_ioc_adc_pin_count = 1;

