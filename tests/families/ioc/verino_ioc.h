// Stand-in for the tools/ioc.py output (task A-05) on any series.
#pragma once
#include "main.h"
#define VR_IOC_I2C_MAX 4
#define VR_IOC_SPI_MAX 4
#define VR_IOC_UART_MAX 4
#define VR_IOC_UART_RX_MASK 0x4u   // USART2 receives
#define VR_IOC_EXTI_MASK 0x2000u   // PC13 button
#ifndef VR_IOC_TIMEBASE_SYSTICK
#define VR_IOC_TIMEBASE_SYSTICK 1
#endif
#ifdef __cplusplus
extern "C" {
#endif
extern I2C_HandleTypeDef* const vr_ioc_i2c[VR_IOC_I2C_MAX];
extern SPI_HandleTypeDef* const vr_ioc_spi[VR_IOC_SPI_MAX];
extern UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX];
extern UART_HandleTypeDef* const vr_ioc_log_uart;
#ifdef __cplusplus
}
#endif
