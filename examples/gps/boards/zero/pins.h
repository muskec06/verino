// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_GPS{0, 10, 11};    // SERCOM0: TX PA10 (D1), RX PA11 (D0)
}  // namespace pins
