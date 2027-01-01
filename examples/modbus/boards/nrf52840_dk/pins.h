// Pins of the modbus example on an nRF52840 DK (written by hand; UARTE0 is the console, so UARTE1, header P3)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{1, 1 * 32 + 2, 1 * 32 + 1};  // TX=P1.02 -> transceiver DI, RX=P1.01 <- RO
constexpr vr::PinId RS485_DE = 1 * 32 + 3;                    // P1.03 -> DE and /RE
}
