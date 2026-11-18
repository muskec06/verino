// Generated from verino.yaml (prototype)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 2 * 16 + 13;            // PC13
constexpr vr::PinId BTN = 0 * 16 + 0;             // PA0
constexpr vr::I2cBus I2C_MAIN{1, 1 * 16 + 7, 1 * 16 + 6};  // I2C1: SDA=PB7, SCL=PB6
}  // namespace pins
