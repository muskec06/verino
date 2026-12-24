#include <verino.h>
#include <bme280.h>
#include <ssd1306.h>
#include "pins.h"

// Core peripherals start automatically before VR_APP(); drivers start together below.
vr::I2c i2c{pins::I2C_MAIN};
Bme280  env{i2c, 0x76};
Ssd1306 oled{i2c, 0x3C};
vr::Pin led{pins::LED, vr::Output};
vr::Pin btn{pins::BTN, vr::InputPullup};

volatile bool pressed = false;   // written in the interrupt, read in the loop
uint8_t page = 0;

static void show(const Bme280::Measurement& m) {
  float hpa = m.pressure_pa / 100;
  vr::log::info("T: %.1f C  H: %.0f %%  P: %.1f hPa", m.temperature_c, m.humidity_pct, hpa);
  oled.clear();
  if (page == 0) { oled.set_text_size(2); oled.printf("%.1f C\n%.0f %%", m.temperature_c, m.humidity_pct); }
  else           { oled.set_text_size(1); oled.printf("Pressure: %.1f hPa", hpa); }
  if (!oled.display()) vr::log::warn("SSD1306 does not answer");
}

VR_APP() {
  if (!vr::begin(oled, env)) vr::log::error("a part is missing");   // it is set up again when it answers

  // Interrupt: the handler only sets a flag; the work happens in the loop.
  btn.on_falling([] { pressed = true; });

  vr::Every blink{500}, sample{1000};
  bool measuring = false;
  for (;;) {
    if (pressed) {                                   // interrupt -> loop
      pressed = false;
      page ^= 1;
      vr::log::info("button: page %u", unsigned(page));
    }
    if (blink) led.toggle();                         // non-blocking timing

    // Non-blocking measurement: trigger, keep looping, read when ready.
    if (sample && !measuring) measuring = env.trigger();
    if (measuring && env.ready()) {
      measuring = false;
      if (auto m = env.read()) show(*m);             // blocking, but bounded (~0.3 ms)
      else vr::log::error("BME280 read failed");
    }
  }
}
