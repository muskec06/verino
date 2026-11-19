// Rotary encoder and pulse counter: turning the knob sets the LED brightness, and the pulses on
// PULSES (a flow meter, a fan tacho, a button) are counted in hardware, so none are lost while the
// program is busy. Both use timers on STM32 and the PCNT unit on ESP32.
#include <verino.h>
#include "pins.h"

vr::Encoder knob{pins::ENC_A, pins::ENC_B};
vr::Counter pulses{pins::PULSES, vr::Counter::Edge::Falling};
vr::Pwm led{pins::LED, 1000};

VR_APP() {
  vr::Every report{1000};
  int32_t shown = 0;
  uint32_t last = 0;
  for (;;) {
    int32_t steps = knob.position() / 4;           // a common encoder gives 4 counts per detent
    if (steps < 0) { knob.reset(); steps = 0; }
    if (steps > 20) { knob.reset(); steps = 0; }   // past the top: start again from dark
    if (steps != shown) {
      shown = steps;
      led.set_duty_permille(uint16_t(steps * 50));
      vr::log::info("knob: %d / 20", int(steps));
    }
    if (report) {
      uint32_t total = pulses.count();
      vr::log::info("pulses: %u total, %u per second", unsigned(total), unsigned(total - last));
      last = total;
    }
  }
}
