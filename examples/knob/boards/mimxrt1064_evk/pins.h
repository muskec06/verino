// Hand-written for the MIMXRT1064-EVK in Renode: GPIO1_IO04..06 carry the encoder and the pulses (counted in
// software on the GPIO interrupts), the LED is FlexPWM4 sm2 A on GPIO4_IO04. Pad configuration is not done yet.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId ENC_A = 4;      // GPIO1_IO04
constexpr vr::PinId ENC_B = 5;      // GPIO1_IO05
constexpr vr::PinId PULSES = 6;     // GPIO1_IO06
constexpr vr::PinId LED = 96 + 4;   // GPIO4_IO04 = FlexPWM4 sm2 A
}  // namespace pins
