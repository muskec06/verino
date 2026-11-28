// Pins of the sdlog example on a BlackPill F411CE (written by hand; SPI1 AF5)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_SD{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6};   // SPI1: SCK=PA5, MOSI=PA7, MISO=PA6
constexpr vr::PinId SD_CS = 0 * 16 + 4;                               // PA4
}  // namespace pins
