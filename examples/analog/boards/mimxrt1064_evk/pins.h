// Hand-written for the MIMXRT1064-EVK in Renode. POT: GPIO_AD_B1_11 = GPIO1_IO27 (ADC1 channel 0). LED PWM:
// GPIO_EMC_04 = GPIO4_IO04 (FlexPWM4 submodule 2, A), servo PWM: GPIO_EMC_06 = GPIO4_IO06 (FlexPWM2 submodule 0, A).
// Pads as in NXP's pin data (chipdata/nxp); not tried on a board.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 27;
constexpr vr::PinId LED = 96 + 4;
constexpr vr::PinId SERVO = 96 + 6;
}  // namespace pins
