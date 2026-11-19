// Hand-written for the family checks; port numbers match the stand-in handle tables in ioc/.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 0 * 16 + 5;                                  // PA5 (Nucleo LD2)
constexpr vr::PinId BTN = 2 * 16 + 13;                                 // PC13 (Nucleo B1)
constexpr vr::I2cBus I2C_MAIN{1, 1 * 16 + 9, 1 * 16 + 8};              // I2C1: SDA=PB9, SCL=PB8
constexpr vr::SpiBus SPI_MAIN{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};  // SPI1: SCK=PA5, MOSI=PA7, MISO=PA6
constexpr vr::PinId CS = 1 * 16 + 6;                                   // PB6
constexpr vr::UartBus UART_MAIN{2, 0 * 16 + 2, 0 * 16 + 3};            // USART2: TX=PA2, RX=PA3
constexpr vr::PinId POT = 0 * 16 + 0;                                  // PA0 (Arduino A0), an ADC input
constexpr vr::PinId DIM = 1 * 16 + 10;                                 // PB10 = TIM2_CH3 on F411
constexpr vr::PinId COUNT = 1 * 16 + 4;                                // PB4 = TIM3_CH1 on F411
constexpr vr::PinId ENC_A = 0 * 16 + 8;                                // PA8 = TIM1_CH1
constexpr vr::PinId ENC_B = 0 * 16 + 9;                                // PA9 = TIM1_CH2
}  // namespace pins
