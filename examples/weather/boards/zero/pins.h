// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 17;                    // PA17, LED "13" (on when high)
constexpr vr::PinId BTN = 14;                    // PA14 (D2), a button to GND
constexpr vr::I2cBus I2C_MAIN{3, 22, 23};        // SERCOM3: SDA PA22, SCL PA23, with pull-ups outside
}  // namespace pins
