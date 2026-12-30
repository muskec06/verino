// Pins of the rtos example on numaker_m032se (written by hand; SPI0 on the Arduino header's pins)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId FLASH_CS = 3;   // PA3 (D10)
constexpr vr::PinId LED = 30;       // PB14, red LED (on when low)
constexpr vr::PinId BTN = 36;       // PC4 (D2), input_irq
constexpr vr::SpiBus SPI_MAIN{0, 2, 0, 1};  // SPI0: SCK=PA2, MOSI=PA0, MISO=PA1
}  // namespace pins
