#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 0 * 16 + 1;     // PA1 = ADC1_IN2
constexpr vr::PinId LED = 1 * 16 + 10;    // PB10 = TIM2_CH3: an LED + 330 ohm to GND (PC13 has no timer)
constexpr vr::PinId SERVO = 1 * 16 + 6;   // PB6 = TIM4_CH1 (AF2)
}  // namespace pins
