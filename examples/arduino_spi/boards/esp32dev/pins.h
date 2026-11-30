#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{3, 18, 23, 19};   // VSPI: SCK 18, MOSI 23, MISO 19
}  // namespace pins
constexpr uint8_t TC_CS = 21;    // MAX31855 chip select
