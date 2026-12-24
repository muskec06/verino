// Nucleo-H743ZI (chipdata/boards/nucleo_h743zi.yaml): sensors on the Arduino header D14/D15, a button from D2 to GND (the board's own B1
// is high when pressed, this example wants a falling edge) and the user LED LD1. The log goes to USART3 (PD8/PD9) through the ST-LINK USB.
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 1 * 16 + 0;                       // PB0 = LD1
constexpr vr::PinId BTN = 6 * 16 + 14;                      // PG14 = D2, pressed = low (pull-up in the chip)
constexpr vr::I2cBus I2C_MAIN{1, 1 * 16 + 9, 1 * 16 + 8};   // I2C1: SDA=PB9 (D14), SCL=PB8 (D15)
}  // namespace pins
