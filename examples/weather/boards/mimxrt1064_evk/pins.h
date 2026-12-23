// Hand-written for the MIMXRT1064-EVK in Renode. LED: GPIO1_IO09 and button: GPIO5_IO00 (WAKEUP, the USER
// button) as in the button example. I2C: LPI2C1 with SCL GPIO_AD_B1_00 = GPIO1_IO16 and SDA GPIO_AD_B1_01 =
// GPIO1_IO17 (D15 and D14 of the Arduino header).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 9;
constexpr vr::PinId BTN = 4 * 32 + 0;
constexpr vr::I2cBus I2C_MAIN{1, 17, 16};
}  // namespace pins
