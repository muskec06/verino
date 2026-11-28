// Hand-written for the MIMXRT1064-EVK in Renode: LPUART2 carries the GPS (LPUART1 is the console). The pad
// configuration is not done yet, so the pin ids only mark the pins as used.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_GPS{2, 0, 1};
}  // namespace pins
