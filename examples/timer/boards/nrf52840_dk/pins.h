// Hand-written for the nRF52840 DK (PinId = port * 32 + pin; pins from Zephyr's board files for the kit).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 13;   // P0.13, LED1 (on when low)
}  // namespace pins
