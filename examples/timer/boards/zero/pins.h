// Hand-written for the Arduino Zero (PinId = port * 32 + pin; LED from Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 17;   // PA17, "13", on when high
}  // namespace pins
