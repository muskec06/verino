#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId ENC_A = 1 * 16 + 6;   // PB6 = TIM4_CH1: encoder A (common pin to GND)
constexpr vr::PinId ENC_B = 1 * 16 + 7;   // PB7 = TIM4_CH2: encoder B
constexpr vr::PinId PULSES = 0 * 16 + 6;  // PA6 = TIM3_CH1: pulses to count (open collector or 3.3 V)
constexpr vr::PinId LED = 1 * 16 + 10;    // PB10 = TIM2_CH3: an LED + 330 ohm to GND
}  // namespace pins
