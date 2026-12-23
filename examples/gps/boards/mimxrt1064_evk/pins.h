// Hand-written for the MIMXRT1064-EVK in Renode: LPUART2 carries the GPS on GPIO1_IO18 and IO19 (LPUART1 is the
// console).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::UartBus UART_GPS{2, 18, 19};
}  // namespace pins
