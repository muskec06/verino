// Hand-written for the nRF52840 DK (PinId = port * 32 + pin; pins from Zephyr's board files for the kit).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 13;                 // P0.13, LED1 (on when low)
constexpr vr::PinId BTN = 11;                 // P0.11, BUTTON1 (low when pressed)
constexpr vr::I2cBus I2C_MAIN{0, 26, 27};     // TWIM0: SDA P0.26, SCL P0.27 (Arduino header)
}  // namespace pins
