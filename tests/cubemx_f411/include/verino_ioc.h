// Stand-in for the tools/ioc.py output (task A-05) -- see src/backends/stm32cube_ioc.cpp.
#pragma once
#include "main.h"
#define VR_IOC_I2C_MAX 4
#define VR_IOC_SPI_MAX 6
#define VR_IOC_UART_MAX 7
#ifdef __cplusplus
extern "C" {
#endif
extern I2C_HandleTypeDef* const vr_ioc_i2c[VR_IOC_I2C_MAX];
#if defined(HAL_SPI_MODULE_ENABLED)
extern SPI_HandleTypeDef* const vr_ioc_spi[VR_IOC_SPI_MAX];
#endif
extern UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX];
extern UART_HandleTypeDef* const vr_ioc_log_uart;
#ifdef __cplusplus
}
#endif
