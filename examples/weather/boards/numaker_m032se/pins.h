// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin; Arduino header, user manual rev 1.00).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 30;                 // PB14, red LED (on when low)
constexpr vr::PinId BTN = 36;                 // PC4 (D2), a button to GND; the board has none
constexpr vr::I2cBus I2C_MAIN{0, 32, 33};     // I2C0: SDA PC0, SCL PC1 (D14, D15), with pull-ups outside
}  // namespace pins
