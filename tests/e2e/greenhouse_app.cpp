// Greenhouse station: BME280 + SSD1306 on I2C, soil moisture on ADC (Phase B: vr::AnalogIn),
// a relay and a status LED; the button switches the display page.
#include <verino.h>
#include <bme280.h>
#include <ssd1306.h>
#include "pins.h"

vr::I2c i2c{pins::I2C_MAIN};
Bme280 env{i2c, 0x76};
Ssd1306 oled{i2c, 0x3C};
vr::Pin led{pins::LED, vr::Output};
vr::Pin relay{pins::RELAY, vr::Output};
vr::Pin btn{pins::BTN, vr::InputPullup};
volatile bool pressed = false;

VR_APP() {
  if (!vr::begin(env, oled)) vr::log::fatal("drivers missing");
  btn.on_falling([](void*) { pressed = true; });
  vr::Every blink{500}, sample{2000};
  bool page = false;
  for (;;) {
    if (pressed) { pressed = false; page = !page; }
    if (blink) led.toggle();
    if (sample) {
      if (auto m = env.read()) {
        relay.write(m->humidity_pct < 40.0f);   // humidifier on below 40 %
        oled.clear();
        if (page) oled.printf("%.0f %% RH", m->humidity_pct);
        else oled.printf("%.1f C", m->temperature_c);
        oled.display();
      } else {
        vr::log::error("BME280 read failed");
      }
    }
  }
}
