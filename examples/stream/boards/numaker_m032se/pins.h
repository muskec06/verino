// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin; Arduino header, user manual rev 1.00).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId SIGNAL = 23;   // PB7 = ADC0_CH7 (A0): pot wiper or a signal of 0 .. 3.3 V
}  // namespace pins
