// Hand-written for the MIMXRT1064-EVK: the user LED D18 is GPIO_AD_B0_09 = GPIO1_IO09 (PinId = (GPIO instance - 1) * 32 + bit).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 9;    // GPIO1_IO09
}  // namespace pins
