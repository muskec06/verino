#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{2, 6, 7, 2};   // SPI2: SCK 6, MOSI 7, MISO 2
}  // namespace pins
constexpr uint8_t TC_CS = 10;    // MAX31855 chip select
