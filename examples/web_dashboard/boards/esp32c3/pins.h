// From examples/analog (same board): the pot's ADC pin and an LED pin.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 3;      // ADC1_CH3 (ADC1 channel n is GPIO n on the C3)
constexpr vr::PinId LED = 2;      // LEDC, any output pin
}  // namespace pins
