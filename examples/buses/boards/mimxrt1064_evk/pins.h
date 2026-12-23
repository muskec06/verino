// Hand-written for the MIMXRT1064-EVK in Renode: flash on LPSPI1 (pins as in the spi-thermo spike), CS GPIO1_IO04;
// GPS on LPUART2, GPIO1_IO18 and IO19 (LPUART1 is the console).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{1, 2 * 32 + 12, 2 * 32 + 14, 2 * 32 + 15};
constexpr vr::PinId FLASH_CS = 4;                    // GPIO1_IO04
constexpr vr::UartBus UART_GPS{2, 18, 19};
}  // namespace pins
