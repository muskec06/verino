// Pins of the rtos example on blackpill_f411ce (written by hand; SPI1 on the Arduino header's pins)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId FLASH_CS = 0 * 16 + 4;  // PA4
constexpr vr::PinId LED = 1 * 16 + 0;       // PB0
constexpr vr::PinId BTN = 1 * 16 + 1;       // PB1, input_irq
constexpr vr::SpiBus SPI_MAIN{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};  // SPI1: SCK=PA5, MOSI=PA7, MISO=PA6
}  // namespace pins
