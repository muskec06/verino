// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId FLASH_CS = 18;              // PA18 (D10)
constexpr vr::PinId LED = 17;                   // PA17, LED "13" (on when high)
constexpr vr::PinId BTN = 14;                   // PA14 (D2), to GND
constexpr vr::SpiBus SPI_MAIN{4, 43, 42, 12};   // SERCOM4: SCK PB11, MOSI PB10, MISO PA12 (the ICSP connector)
}  // namespace pins
