// Continuous sampling: SIGNAL is sampled at 20 kHz by DMA (20 kHz is the lowest rate the ESP32 can
// stream). The loop takes the samples as they come and, once a second, logs how many arrived and
// their minimum, maximum and mean: about 20000 per second, steady on a pot, spread on mains hum.
#include <verino.h>
#include "pins.h"

vr::AnalogStream signal{pins::SIGNAL, vr::khz(20)};

VR_APP() {
  vr::Every report{1000};
  uint32_t count = 0, sum = 0;
  uint16_t lo = 0xFFFF, hi = 0, buf[64];
  for (;;) {
    size_t n = signal.read(buf, 64);
    if (n == 0) vr::delay_ms(1);   // nothing yet: let the idle task run (it feeds the task watchdog)
    for (size_t i = 0; i < n; ++i) {
      lo = buf[i] < lo ? buf[i] : lo;
      hi = buf[i] > hi ? buf[i] : hi;
      sum += buf[i];
    }
    count += uint32_t(n);
    if (report && count) {
      vr::log::info("%u samples/s, %u .. %u mV, mean %u mV", unsigned(count), unsigned(signal.to_mv(lo)),
                    unsigned(signal.to_mv(hi)), unsigned(signal.to_mv(uint16_t(sum / count))));
      count = sum = 0;
      lo = 0xFFFF;
      hi = 0;
    }
  }
}
