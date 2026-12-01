// From examples/analog (same board): the pot's ADC pin and an LED pin.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 34;     // ADC1_CH6, input only; ADC1 keeps working with Wi-Fi on
constexpr vr::PinId LED = 2;      // LEDC, any output pin
}  // namespace pins
