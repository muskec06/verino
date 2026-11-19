// Size benchmark baseline: LED blink with Verino.
#include <verino.h>
#include "pins.h"

vr::Pin led{pins::LED, vr::Output};

VR_APP() {
  led.begin();
  for (;;) {
    led.toggle();
    vr::delay_ms(500);
  }
}
