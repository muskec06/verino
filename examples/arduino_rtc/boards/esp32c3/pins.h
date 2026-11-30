// Hand-written for the ESP32-C3 (the C3 has no fixed I2C pins; GPIO4/5 are free on the DevKitM-1)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::I2cBus I2C_MAIN{0, 4, 5};                    // SDA 4, SCL 5
}  // namespace pins
