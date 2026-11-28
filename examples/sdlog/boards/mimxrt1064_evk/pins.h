// Hand-written for the MIMXRT1064-EVK in Renode: SD card on LPSPI1 (SCK GPIO3_IO12, SDO GPIO3_IO14, SDI GPIO3_IO15
// as in the spi-thermo spike) with chip select GPIO1_IO04. Pad mux is not done yet, so the ids only mark the pins.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_SD{1, 2 * 32 + 12, 2 * 32 + 14, 2 * 32 + 15};
constexpr vr::PinId SD_CS = 4;   // GPIO1_IO04
}  // namespace pins
