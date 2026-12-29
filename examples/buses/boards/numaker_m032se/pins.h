// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin; Arduino header, user manual rev 1.00).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{0, 2, 0, 1};    // SPI0: SCK PA2 (D13), MOSI PA0 (D11), MISO PA1 (D12)
constexpr vr::PinId FLASH_CS = 3;             // PA3 (D10)
constexpr vr::UartBus UART_GPS{1, 19, 18};    // UART1: TX PB3 (D1), RX PB2 (D0)
}  // namespace pins
