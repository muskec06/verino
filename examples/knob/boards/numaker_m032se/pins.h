// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin; Arduino header, user manual rev 1.00).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId ENC_A = 36;    // PC4 (D2)
constexpr vr::PinId ENC_B = 37;    // PC5 (D3)
constexpr vr::PinId PULSES = 7;    // PA7 (D6)
constexpr vr::PinId LED = 30;      // PB14 = PWM1_CH1, red LED (on when low)
}  // namespace pins
