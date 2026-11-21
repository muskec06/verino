// Pins of the modbus example on an ESP32-DevKitC (written by hand; UART2 on its IO_MUX pins)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{2, 17, 16};  // U2TXD=GPIO17 -> transceiver DI, U2RXD=GPIO16 <- RO
constexpr vr::PinId RS485_DE = 4;             // GPIO4 -> DE and /RE
}  // namespace pins
