// Analog in without PWM: a potentiometer (3.3 V - wiper on POT - GND) is read every 100 ms and logged
// when the value changes by more than a small step; the LED lights above half scale.
#include <verino.h>
#include "pins.h"

vr::AnalogIn pot{pins::POT};
vr::Pin led{pins::LED, vr::Output};

VR_APP() {
  vr::Every sample{100};
  int32_t shown = -1000;
  for (;;) {
    if (!sample) continue;
    auto raw = pot.read_raw();
    if (!raw) { vr::log::error("ADC read failed"); continue; }
    led.write(*raw > 2047);
    int32_t v = int32_t(*raw);
    if (v - shown > 40 || shown - v > 40) {
      shown = v;
      vr::log::info("pot: %u / 4095  %u mV", unsigned(*raw), unsigned(pot.read_mv().value_or(0)));
    }
  }
}
