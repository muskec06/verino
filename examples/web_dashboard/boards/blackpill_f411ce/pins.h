// From examples/analog (same board): the pot's ADC pin and an LED pin.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 0 * 16 + 1;     // PA1 = ADC1_IN1
constexpr vr::PinId LED = 1 * 16 + 10;    // PB10 = TIM2_CH3: an LED + 330 ohm to GND (PC13 has no timer)
}  // namespace pins
