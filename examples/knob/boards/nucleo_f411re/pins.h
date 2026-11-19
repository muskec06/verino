#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId ENC_A = 1 * 16 + 6;   // PB6 = TIM4_CH1 (Arduino D10)
constexpr vr::PinId ENC_B = 1 * 16 + 7;   // PB7 = TIM4_CH2 (Morpho CN7-21)
constexpr vr::PinId PULSES = 0 * 16 + 6;  // PA6 = TIM3_CH1 (Arduino D12)
constexpr vr::PinId LED = 0 * 16 + 5;     // PA5 = LD2 = TIM2_CH1
}  // namespace pins
