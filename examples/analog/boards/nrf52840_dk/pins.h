// Hand-written for the nRF52840 DK (PinId = port * 32 + pin; pins from Zephyr's board files for the kit).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 3;           // P0.03 = AIN1 (Arduino A0)
constexpr vr::PinId LED = 13;          // P0.13, LED1 (on when low, so it is dark at full duty)
constexpr vr::PinId SERVO = 32 + 4;    // P1.04 (Arduino D3)
}  // namespace pins
