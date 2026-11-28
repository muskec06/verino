// Pins of the sdlog example on an ESP32-C3 DevKitM-1 (written by hand; SPI2 on its IO_MUX pins)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_SD{2, 6, 7, 2};   // FSPICLK=GPIO6, FSPID=GPIO7 (MOSI), FSPIQ=GPIO2 (MISO)
constexpr vr::PinId SD_CS = 10;            // FSPICS0=GPIO10
}  // namespace pins
