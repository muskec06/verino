// Pins of the rtos example on nrf52840_dk (written by hand)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId FLASH_CS = 32 + 12;  // P1.12
constexpr vr::PinId LED = 13;  // P0.13, LED1
constexpr vr::PinId BTN = 11;  // P0.11, button 1, input_irq
constexpr vr::SpiBus SPI_MAIN{3, 32 + 15, 32 + 13, 32 + 14};  // SPIM3: SCK=P1.15, MOSI=P1.13, MISO=P1.14
}  // namespace pins
