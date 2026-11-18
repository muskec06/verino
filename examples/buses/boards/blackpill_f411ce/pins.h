// Generated from verino.yaml (prototype)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};  // SPI1: SCK=PA5, MOSI=PA7, MISO=PA6
constexpr vr::PinId FLASH_CS = 0 * 16 + 4;                              // PA4
constexpr vr::UartBus UART_GPS{2, 0 * 16 + 2, 0 * 16 + 3};              // USART2: TX=PA2, RX=PA3
}  // namespace pins
