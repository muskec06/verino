#pragma once
#include <verino.h>
#include "sdkconfig.h"
namespace pins {
#if CONFIG_IDF_TARGET_ESP32S2
constexpr vr::PinId WAVE = 17;   // DAC channel 1
constexpr vr::PinId RAMP = 18;   // DAC channel 2
#else
constexpr vr::PinId WAVE = 25;   // DAC channel 1
constexpr vr::PinId RAMP = 26;   // DAC channel 2
#endif
}  // namespace pins
