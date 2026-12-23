// Hand-written for the MIMXRT1064-EVK in Renode. SIGNAL: GPIO_AD_B1_11 = GPIO1_IO27 (ADC1 channel 0), the same pad
// as examples/analog's POT.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId SIGNAL = 27;
}  // namespace pins
