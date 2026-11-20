#pragma once
#include <verino.h>
namespace pins {
constexpr vr::I2cBus I2C_MAIN{1, 1 * 16 + 9, 1 * 16 + 8};   // I2C1: SDA PB9 (D14), SCL PB8 (D15)
}  // namespace pins
