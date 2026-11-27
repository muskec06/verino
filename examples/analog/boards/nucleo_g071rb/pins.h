#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 0 * 16 + 1;     // PA1 = ADC_IN1
constexpr vr::PinId LED = 1 * 16 + 10;    // PB10 = TIM2_CH3 (AF2): an LED + 330 ohm to GND
constexpr vr::PinId SERVO = 1 * 16 + 4;   // PB4 = TIM3_CH1 (AF1)
}  // namespace pins
