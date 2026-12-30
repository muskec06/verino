// Button example: each press (falling edge, on an interrupt) toggles the LED and logs the count.
#include <verino.h>
#include "pins.h"   // boards/<board>/pins.h: the LED and the button of each board

namespace {
vr::Pin led{pins::LED, vr::Output};
vr::Pin btn{pins::BUTTON, vr::InputPullup};
volatile unsigned g_presses = 0;
}  // namespace

VR_APP() {
  btn.on_falling([] { g_presses = g_presses + 1; });
  unsigned seen = 0;
  bool on = false;
  vr::log::info("BTN ready");
  for (;;) {
    if (g_presses != seen) {
      seen = g_presses;
      on = !on;
      led.write(on);
      vr::log::info("BTN press %u led %s", seen, on ? "on" : "off");
    }
    vr::delay_ms(5);
  }
}
