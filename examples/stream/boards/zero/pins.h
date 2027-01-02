// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId SIGNAL = 2;   // PA2 (A0): pot wiper or a signal of 0 .. 3.3 V
}  // namespace pins
