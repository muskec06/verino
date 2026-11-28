// Hand-written for the ESP32-C3: SPI2 on its default FSPI pins, UART1 on free pins (GPIO20/21 are the console)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId FLASH_CS = 10;           // spi_cs (FSPICS0)
constexpr vr::SpiBus SPI_MAIN{2, 6, 7, 2};   // FSPICLK=GPIO6, FSPID=GPIO7, FSPIQ=GPIO2
constexpr vr::UartBus UART_GPS{1, 4, 5};     // U1TXD=GPIO4, U1RXD=GPIO5
}  // namespace pins
