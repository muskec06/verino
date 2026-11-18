// Generated from verino.yaml (prototype)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 2;                      // GPIO2
constexpr vr::PinId BTN = 0;                      // GPIO0 (BOOT)
constexpr vr::I2cBus I2C_MAIN{0, 21, 22};         // I2C0: SDA=GPIO21, SCL=GPIO22
}  // namespace pins
