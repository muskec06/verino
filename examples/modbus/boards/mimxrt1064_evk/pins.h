// Hand-written for the MIMXRT1064-EVK in Renode: LPUART2 carries the RS-485 transceiver (LPUART1 is the
// console), DE and /RE share GPIO1_IO10.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_RS485{2, 18, 19};
constexpr vr::PinId RS485_DE = 10;
}  // namespace pins
