// Pins of the modbus example on a Nucleo-F401RE (written by hand; USART2 is the ST-Link console, so USART1
// AF7 on PA9/PA10, header CN5/CN9)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{1, 0 * 16 + 9, 0 * 16 + 10};  // USART1: TX=PA9 -> DI, RX=PA10 <- RO
constexpr vr::PinId RS485_DE = 0 * 16 + 1;                     // PA1 -> DE and /RE
}  // namespace pins
