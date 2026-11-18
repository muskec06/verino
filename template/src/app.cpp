#include <verino.h>
#include "pins.h"

vr::Pin led{pins::LED, vr::Output};

VR_APP() {
  vr::Every blink{500};
  for (;;) {
    if (blink) led.toggle();
  }
}
