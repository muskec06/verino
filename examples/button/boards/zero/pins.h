// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 17;                     // PA17, LED "13" (on when high)
constexpr vr::PinId BUTTON = 14;                  // PA14 (D2), to GND
}  // namespace pins
