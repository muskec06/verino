#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 0 * 16 + 3;     // PA3 = ADC1_INP15 (Arduino A0)
constexpr vr::PinId LED = 1 * 16 + 0;     // PB0 = LD1 = TIM3_CH3
constexpr vr::PinId SERVO = 3 * 16 + 15;  // PD15 = TIM4_CH4 (Arduino D9)
}  // namespace pins
