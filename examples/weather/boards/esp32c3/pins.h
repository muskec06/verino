// Hand-written for the ESP32-C3 (the C3 has no fixed I2C pins; GPIO4/5 are free on the DevKitM-1)
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId LED = 3;                // output
constexpr vr::PinId BTN = 0;                // input_irq
constexpr vr::I2cBus I2C_MAIN{0, 4, 5};     // I2C0_SDA=GPIO4, I2C0_SCL=GPIO5
}  // namespace pins
