// Periodic callbacks: a 2 Hz timer blinks the LED from its interrupt, a 1 kHz timer counts ticks.
// Once a second the main loop compares the ticks with millis(): both come from the same crystal, so
// they stay together. Callbacks run in interrupt context: they only toggle a pin or add one.
#include <verino.h>
#include "pins.h"

vr::Pin led{pins::LED, vr::Output};
volatile uint32_t ticks = 0;

vr::Timer blink{vr::hz(2), [](void*) { led.toggle(); }};
vr::Timer counter{vr::khz(1), [](void*) { ticks = ticks + 1; }};

VR_APP() {
  vr::Every report{1000};
  uint32_t start_ms = vr::millis(), start_ticks = ticks;
  for (;;) {
    if (!report) continue;
    uint32_t t = ticks;
    vr::log::info("1 kHz timer: %u ticks, millis: %u", unsigned(t - start_ticks), unsigned(vr::millis() - start_ms));
  }
}
