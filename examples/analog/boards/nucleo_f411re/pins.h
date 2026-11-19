#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 0 * 16 + 0;     // PA0 = ADC1_IN0 (Arduino A0)
constexpr vr::PinId LED = 0 * 16 + 5;     // PA5 = LD2 = TIM2_CH1
constexpr vr::PinId SERVO = 1 * 16 + 6;   // PB6 = TIM4_CH1 (Arduino D10)
}  // namespace pins
