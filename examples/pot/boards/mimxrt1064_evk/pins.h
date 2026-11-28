// Hand-written for the MIMXRT1064-EVK in Renode. POT is GPIO_AD_B1_11 (GPIO1_IO27, ADC1 channel 0); the
// pad to channel table is in src/backends/mcuxpresso.cpp and is not yet checked on a real board.
// LED: GPIO1_IO09 (the user LED in the button example). Pad configuration is not done yet.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 27;
constexpr vr::PinId LED = 9;
}  // namespace pins
