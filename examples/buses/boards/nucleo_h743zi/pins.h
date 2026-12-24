#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};  // SPI1: SCK=PA5, MOSI=PA7, MISO=PA6
constexpr vr::PinId FLASH_CS = 0 * 16 + 4;                              // PA4
constexpr vr::UartBus UART_GPS{1, 1 * 16 + 6, 1 * 16 + 7};              // USART1: TX=PB6 (D1), RX=PB7 (D0); USART3 is the ST-LINK console
}  // namespace pins
