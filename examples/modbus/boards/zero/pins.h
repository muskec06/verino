// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{0, 10, 11};    // SERCOM0: TX PA10 (D1) -> DI, RX PA11 (D0) <- RO
constexpr vr::PinId RS485_DE = 20;              // PA20 (D6) -> DE and /RE
}  // namespace pins
