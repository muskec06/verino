// Pins of the modbus example on a Blue Pill F103C8 (written by hand; USART2 on PA2/PA3, no remap)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{2, 0 * 16 + 2, 0 * 16 + 3};  // USART2: TX=PA2 -> DI, RX=PA3 <- RO
constexpr vr::PinId RS485_DE = 0 * 16 + 1;                    // PA1 -> DE and /RE
}  // namespace pins
