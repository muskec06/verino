// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId ENC_A = 14;    // PA14 (D2)
constexpr vr::PinId ENC_B = 9;     // PA9 (D3)
constexpr vr::PinId PULSES = 20;   // PA20 (D6)
constexpr vr::PinId LED = 17;      // PA17 = TCC2/WO1, LED "13" (on when high)
}  // namespace pins
