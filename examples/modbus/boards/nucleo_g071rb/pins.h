// Pins of the modbus example on a Nucleo-G071RB (written by hand; USART2 is the ST-Link console, so USART1
// AF1 on PC4/PC5)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{1, 2 * 16 + 4, 2 * 16 + 5};  // USART1: TX=PC4 -> DI, RX=PC5 <- RO
constexpr vr::PinId RS485_DE = 0 * 16 + 1;                    // PA1 -> DE and /RE
}  // namespace pins
