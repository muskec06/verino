// External RAM, the Verino way: one app for boards with and without PSRAM, no heap and no #if. The pin tool
// writes the board's PSRAM into pins::EXT_RAM_BYTES (brief `ext_ram: true`) and checks sdkconfig against it;
// VR_EXT_RAM puts the static ring there when the build has PSRAM, else it is ordinary internal RAM. So the
// ring is 1 MB (262 144 samples, over four minutes at 1 kHz) on an ESP32-S3 N8R8 or N8R2 and 16 KB on an
// ESP32-C3. A sample is recorded every millisecond; once a second the last second of samples is read back.
#include <verino.h>

#include "pins.h"

namespace {

constexpr size_t kSamples = pins::EXT_RAM_BYTES >= 2 * 1024 * 1024 ? 256 * 1024 : 4 * 1024;
VR_EXT_RAM uint32_t ring[kSamples];

uint32_t sample(uint32_t n) { return n * 2654435761u; }   // checkable later without a second copy

}  // namespace

VR_APP() {
  vr::log::info("EXT board PSRAM %u KB; ring %u samples (%u KB) in %s", unsigned(pins::EXT_RAM_BYTES / 1024),
                unsigned(kSamples), unsigned(sizeof ring / 1024), vr::in_ext_ram(ring) ? "PSRAM" : "internal RAM");
  uint32_t n = 0;
  uint32_t next = vr::millis();
  vr::Every every{1000};
  for (;;) {
    while (int32_t(vr::millis() - next) >= 0) {   // one sample per millisecond, caught up after a delay
      ring[n % kSamples] = sample(n);
      n++;
      next++;
    }
    if (every) {
      const uint32_t from = n > 1000 ? n - 1000 : 0;
      uint32_t bad = 0;
      for (uint32_t k = from; k < n; k++) bad += ring[k % kSamples] != sample(k);
      const uint32_t kept = n < kSamples ? n : kSamples;
      vr::log::info("EXT samples %u, history %u s, %s", unsigned(n), unsigned(kept / 1000),
                    bad ? "check FAILED" : "check ok");
    }
    vr::delay_ms(1);
  }
}
