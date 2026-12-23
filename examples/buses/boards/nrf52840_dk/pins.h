// Hand-written for the nRF52840 DK (PinId = port * 32 + pin; pins from Zephyr's board files for the kit).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{3, 32 + 15, 32 + 13, 32 + 14};   // SPIM3: SCK P1.15, MOSI P1.13, MISO P1.14 (Arduino header)
constexpr vr::PinId FLASH_CS = 32 + 12;                       // P1.12, D10
constexpr vr::UartBus UART_GPS{1, 32 + 2, 32 + 1};             // UARTE1: TX P1.02, RX P1.01 (D1, D0)
}  // namespace pins
