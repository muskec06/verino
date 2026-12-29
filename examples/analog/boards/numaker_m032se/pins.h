// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin; Arduino header, user manual rev 1.00).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 23;     // PB7 = ADC0_CH7 (A0)
constexpr vr::PinId LED = 30;     // PB14 = PWM1_CH1, red LED (on when low, so it is dark at full duty)
constexpr vr::PinId SERVO = 34;   // PC2 = PWM1_CH3 (D5)
}  // namespace pins
