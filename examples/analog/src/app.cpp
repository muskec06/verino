// Analog in, PWM out: a potentiometer (3.3 V - wiper on POT - GND) sets the brightness of an LED
// (1 kHz PWM) and the angle of a hobby servo (50 Hz, 1..2 ms pulses). Two frequencies need two
// timers on STM32; Verino picks them from the pins.
#include <verino.h>
#include "pins.h"

vr::AnalogIn pot{pins::POT};
vr::Pwm led{pins::LED, 1000};
vr::Pwm servo{pins::SERVO, 50};

VR_APP() {
  vr::Every sample{50};
  uint32_t n = 0;
  for (;;) {
    if (!sample) continue;
    auto raw = pot.read_raw();
    if (!raw) { vr::log::error("ADC read failed"); continue; }
    uint16_t permille = uint16_t(uint32_t(*raw) * 1000 / 4095);
    led.set_duty_permille(permille);
    servo.set_duty_permille(uint16_t(50 + permille / 20));   // 50..100 per mille of 20 ms = 1..2 ms
    if (++n % 10 == 0) vr::log::info("pot: %u / 4095  %u mV  led %u per mille", unsigned(*raw),
                                     unsigned(pot.read_mv().value_or(0)), unsigned(permille));
  }
}
