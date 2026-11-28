// Pins of the rtos example on an ESP32-C3 DevKitM-1 (written by hand; SPI2 on its IO_MUX pins)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId FLASH_CS = 10;          // spi_cs
constexpr vr::PinId LED = 3;                // output
constexpr vr::PinId BTN = 0;                // input_irq
constexpr vr::SpiBus SPI_MAIN{2, 6, 7, 2};  // FSPICLK=GPIO6, FSPID=GPIO7, FSPIQ=GPIO2
}  // namespace pins
