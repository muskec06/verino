#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};   // SPI1: SCK PA5, MOSI PA7, MISO PA6
}  // namespace pins
constexpr uint8_t TC_CS = PA4;   // MAX31855 chip select
