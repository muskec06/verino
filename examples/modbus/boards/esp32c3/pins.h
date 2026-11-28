// Pins of the modbus example on an ESP32-C3 DevKitM-1 (written by hand; UART1 through the GPIO matrix)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{1, 7, 8};  // U1TXD=GPIO7 -> transceiver DI, U1RXD=GPIO8 <- RO
constexpr vr::PinId RS485_DE = 3;           // GPIO3 -> DE and /RE
}  // namespace pins
