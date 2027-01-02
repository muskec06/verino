// vr::AnalogOut on the SAM D21's one output, PA2: a 1 Hz triangle over the whole range, one step of the 8 bit every 1.96 ms.
// examples/dac needs two outputs (ESP32).
#include <verino.h>

vr::AnalogOut wave{2};   // PA2 (A0)

VR_APP() {
  vr::log::info("wave on PA2");
  for (uint32_t t0 = vr::millis();;) {
    const uint32_t at = (vr::millis() - t0) % 1000u * 510u / 1000u;
    wave.write_raw(uint8_t(at < 256u ? at : 510u - at));
    vr::delay_ms(1);
  }
}
