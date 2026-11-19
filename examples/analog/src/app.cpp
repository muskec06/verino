// Analog input example: a potentiometer between 3.3 V and GND, wiper on POT.
// Logs the raw value and the calibrated voltage five times a second; the LED is on above half.
#include <verino.h>
#include "pins.h"

vr::AnalogIn pot{pins::POT};
vr::Pin led{pins::LED, vr::Output};

VR_APP() {
  vr::Every sample{200};
  for (;;) {
    if (!sample) continue;
    auto raw = pot.read_raw();
    auto mv = pot.read_mv();
    if (!raw || !mv) { vr::log::error("ADC read failed"); continue; }
    vr::log::info("pot: %u / 4095  %u mV", unsigned(*raw), unsigned(*mv));
    led.write(*raw > 2048);
  }
}
