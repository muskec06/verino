// Nucleo-G474RE (chipdata/boards/nucleo_g474re.yaml): sensors on the Arduino header D14/D15, the user
// button B1 and the user LED LD2. The log goes to USART2 (PA2/PA3) through the ST-LINK USB.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 0 * 16 + 5;                       // PA5 = LD2 (Arduino D13)
constexpr vr::PinId BTN = 2 * 16 + 13;                      // PC13 = B1, pressed = low (board pull-up)
constexpr vr::I2cBus I2C_MAIN{1, 1 * 16 + 9, 1 * 16 + 8};   // I2C1: SDA=PB9 (D14), SCL=PB8 (D15)
}  // namespace pins
