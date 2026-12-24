// Pins of the rtos example on mimxrt1064_evk (written by hand)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId FLASH_CS = 4;  // GPIO1_IO04
constexpr vr::PinId LED = 9;  // GPIO1_IO09, the user LED
constexpr vr::PinId BTN = 3;  // GPIO1_IO03, input_irq
constexpr vr::SpiBus SPI_MAIN{1, 2 * 32 + 12, 2 * 32 + 14, 2 * 32 + 15};  // LPSPI1: SCK=GPIO3_IO12, SDO=GPIO3_IO14, SDI=GPIO3_IO15
}  // namespace pins
