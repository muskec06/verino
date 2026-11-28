// Hand-written for the MIMXRT1064-EVK in Renode: FlexCAN1. Pad configuration is not done yet, so the pin ids only mark
// the pins as used (on the EVK board FlexCAN1 is on GPIO_AD_B0_08/09 = GPIO1_IO08/09, but that is not checked).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{1, 8, 9};
}  // namespace pins
