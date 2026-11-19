// SSD1306 basic example (128x64, I2C): a counter on the display.
#include <verino.h>
#include <ssd1306.h>
#include "pins.h"

vr::I2c i2c{pins::I2C_MAIN};
Ssd1306 oled{i2c, 0x3C};

VR_APP() {
  if (!vr::begin(oled)) vr::log::fatal("drivers missing");
  vr::Every tick{1000};
  unsigned n = 0;
  for (;;) {
    if (!tick) continue;
    oled.clear();
    oled.set_text_size(2);
    oled.printf("Verino\n%u", n++);
    oled.display();
  }
}
