// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId BUTTON = 14;   // PA14 (D2), to GND: no warning
constexpr vr::PinId LOAD = 20;     // PA20 (D6)
}  // namespace pins
