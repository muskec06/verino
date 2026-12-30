// The body of both short-name checks (tests/short_names on three chips, tests/native/test/test_short_names on the host).
// <cmath> and <unistd.h> first: their log() and sleep() are the names most likely to clash.
#pragma once
#include <cmath>
#include <unistd.h>
#include <verino.h>
#include <verino_settings.h>
#include <verino_sleep.h>
#include <verino_watchdog.h>
#include "../../families/include/pins.h"

using namespace vr;

Pin led{pins::LED, Output};
Pin btn{pins::BTN, InputPullup};
I2c i2c{pins::I2C_MAIN};
I2cDevice sensor{i2c, 0x76};
Spi spi{pins::SPI_MAIN};
SpiDevice flash{spi, pins::CS, mhz(8)};
Uart uart{pins::UART_MAIN, 115200};
AnalogIn pot{pins::POT};
Pwm dim{pins::DIM, 1000};
Counter pulses{pins::COUNT, Counter::Edge::Falling};
volatile uint32_t ticks = 0;
Timer tick{hz(100), [](void*) { ticks = ticks + 1; }};
Settings cfg{"app"};

inline uint32_t short_names_once() {
  const uint32_t boots = cfg.get<uint32_t>("boots").value_or(0) + 1;
  if (cfg.set("boots", boots) != Err::Ok) log::warn("not saved");
  Every blink{500};
  led.write(High);
  delay_ms(5);
  { NoIrq lock; ticks = 0; }
  if (blink || !btn.read()) led.toggle();
  sleep::light(20);
  uint8_t id = 0;
  if (sensor.read_reg(0xD0, &id, 1) != Err::Ok) log::info("no sensor after %u ms", unsigned(millis()));
  watchdog::feed();
  log::info("natural logarithm of 2: %.3f", std::log(2.0));   // with the namespace open, the C function needs its std::
  if (boots > 1000000) restart();
  return boots;
}
