// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 2;      // PA2 (A0)
constexpr vr::PinId LED = 17;     // PA17 = TCC2/WO1, LED "13" (on when high)
constexpr vr::PinId SERVO = 18;   // PA18 = TCC0/WO2 (D10)
}  // namespace pins
