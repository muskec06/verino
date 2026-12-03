// Hand-written for the MIMXRT1064-EVK in Renode. SIGNAL: GPIO_AD_B1_11 = GPIO1_IO27 (ADC1 channel 0), the same pad
// as examples/analog's POT. The pad to channel table is from the Teensy 4 core and not checked against the RT1064
// manual (see mcuxpresso.cpp). Pad mux is not done yet, so on a real board nothing reaches the pin.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId SIGNAL = 27;
}  // namespace pins
