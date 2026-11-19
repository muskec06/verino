// DAC output: a 1 Hz sine wave on WAVE (64 steps from a table, set by a 64 Hz timer) and a slow
// 0 .. 3.3 V ramp on RAMP. Watch them with a multimeter or a scope; 8 bit, about 13 mV a step.
#include <verino.h>
#include "pins.h"

vr::AnalogOut wave{pins::WAVE};
vr::AnalogOut ramp{pins::RAMP};

// round(127.5 + 127.5 * sin(2 * pi * i / 64)), i = 0..63
constexpr uint8_t kSine[64] = {
    128, 140, 152, 165, 176, 188, 198, 208, 218, 226, 234, 240, 245, 250, 253, 254,
    255, 254, 253, 250, 245, 240, 234, 226, 218, 208, 198, 188, 176, 165, 152, 140,
    128, 115, 103, 90,  79,  67,  57,  47,  37,  29,  21,  15,  10,  5,   2,   1,
    0,   1,   2,   5,   10,  15,  21,  29,  37,  47,  57,  67,  79,  90,  103, 115};
volatile uint8_t step = 0;
vr::Timer sine{vr::hz(64), [](void*) {
  wave.write_raw(kSine[step]);
  step = uint8_t((step + 1) & 63);
}};

VR_APP() {
  for (uint16_t mv = 0;; mv = uint16_t(mv >= 3300 ? 0 : mv + 100)) {
    ramp.write_mv(mv);
    vr::log::info("ramp: %u mV", unsigned(mv));
    vr::delay_ms(500);
  }
}
