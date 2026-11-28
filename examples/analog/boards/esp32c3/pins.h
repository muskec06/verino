#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 3;      // ADC1_CH3 (ADC1 channel n is GPIO n on the C3)
constexpr vr::PinId LED = 2;      // LEDC, any output pin
constexpr vr::PinId SERVO = 6;    // GPIO18/19 are the C3's USB pins
}  // namespace pins
