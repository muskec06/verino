// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin): UART1 on the Arduino header, D1 = PB3 (TX) and D0 = PB2 (RX).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_GPS{1, 19, 18};
}  // namespace pins
