// Stand-in for the tools/ioc.py output (task A-05): from the GPIO labels in the .ioc.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 2 * 16 + 13;                     // PC13 (LED_Pin)
constexpr vr::PinId BTN = 0 * 16 + 0;                      // PA0 (BTN_Pin), EXTI0 falling
constexpr vr::I2cBus I2C_MAIN{1, 1 * 16 + 7, 1 * 16 + 6};  // I2C1 = hi2c1: SDA=PB7, SCL=PB6
}  // namespace pins
