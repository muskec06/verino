// Generated from verino.yaml (prototype); same pins as the Nucleo-F446RE and F411RE (same Arduino header)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};  // SPI1: SCK=PA5, MOSI=PA7, MISO=PA6
constexpr vr::PinId FLASH_CS = 0 * 16 + 4;                              // PA4
constexpr vr::UartBus UART_GPS{1, 0 * 16 + 9, 0 * 16 + 10};             // USART1: TX=PA9, RX=PA10 (USART2 is the ST-Link console)
}  // namespace pins
