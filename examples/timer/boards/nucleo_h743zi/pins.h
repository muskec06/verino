#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 0 * 16 + 5;    // PA5 = Arduino D13 = TIM2_CH1 (the board's own LEDs have no channel of TIM1 to TIM5)
}  // namespace pins
