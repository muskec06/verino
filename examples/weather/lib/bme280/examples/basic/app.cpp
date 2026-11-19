// BME280 basic example: temperature, humidity and pressure once a second.
#include <verino.h>
#include <bme280.h>
#include "pins.h"

vr::I2c i2c{pins::I2C_MAIN};
Bme280 env{i2c, 0x76};

VR_APP() {
  if (!vr::begin(env)) vr::log::fatal("drivers missing");
  vr::Every sample{1000};
  for (;;) {
    if (!sample) continue;
    if (auto m = env.read()) vr::log::info("%.2f C  %.1f %%  %.0f Pa", m->temperature_c, m->humidity_pct, m->pressure_pa);
    else vr::log::error("BME280 read failed");
  }
}
