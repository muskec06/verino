// Pins of the sdlog example on an ESP32-DevKitC (written by hand; VSPI on its IO_MUX pins)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_SD{3, 18, 23, 19};   // VSPICLK=GPIO18, VSPID=GPIO23 (MOSI), VSPIQ=GPIO19 (MISO)
constexpr vr::PinId SD_CS = 5;                // GPIO5
}  // namespace pins
