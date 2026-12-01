// PSRAM example (ESP32-WROVER, ESP32-S3-WROOM-1 N8R2 / N8R8): buffers larger than the chip's internal RAM,
// with ESP-IDF's own API. heap_caps_malloc(MALLOC_CAP_SPIRAM) takes them from the external RAM at run time;
// EXT_RAM_BSS_ATTR puts a static buffer there at link time. Verino's core stays heap-free: this is plain
// ESP-IDF in the application. The app records a sample every millisecond into a 1 MB ring (262 144 samples,
// over four minutes of history) and checks both buffers once a second.
#include <verino.h>

#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_psram.h>

// A static table in PSRAM: needs CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY (sdkconfig-*.defaults).
EXT_RAM_BSS_ATTR static uint8_t g_table[256 * 1024];

namespace {

constexpr size_t kRingSamples = 256 * 1024;   // 1 MB of uint32_t

uint32_t sample(uint32_t n) { return n * 2654435761u; }   // a value we can check later without storing it twice

unsigned kb(size_t bytes) { return unsigned(bytes / 1024); }

}  // namespace

VR_APP() {
  if (!esp_psram_is_initialized()) {
    vr::log::error("no PSRAM: build for a module with PSRAM (see platformio.ini)");
    return;
  }
  vr::log::info("PSRAM %u KB, heap free: external %u KB, internal %u KB", kb(esp_psram_get_size()),
                kb(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)), kb(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));

  auto* ring = static_cast<uint32_t*>(heap_caps_malloc(kRingSamples * sizeof(uint32_t), MALLOC_CAP_SPIRAM));
  if (ring == nullptr) {
    vr::log::error("1 MB ring: allocation failed");
    return;
  }
  vr::log::info("ring 1024 KB in %s, table %u KB in %s", esp_ptr_external_ram(ring) ? "PSRAM" : "internal RAM",
                kb(sizeof g_table), esp_ptr_external_ram(g_table) ? "PSRAM" : "internal RAM");

  for (size_t i = 0; i < sizeof g_table; i++) g_table[i] = uint8_t(i * 7);

  uint32_t n = 0;                 // samples recorded so far
  uint32_t next = vr::millis();
  vr::Every every{1000};
  for (;;) {
    while (int32_t(vr::millis() - next) >= 0) {   // one sample per millisecond, caught up after a delay
      ring[n % kRingSamples] = sample(n);
      n++;
      next++;
    }
    if (every) {
      // check the last second of samples and every 4 KB of the table
      const uint32_t from = n > 1000 ? n - 1000 : 0;
      uint32_t bad = 0;
      for (uint32_t k = from; k < n; k++) bad += ring[k % kRingSamples] != sample(k);
      for (size_t i = 0; i < sizeof g_table; i += 4096) bad += g_table[i] != uint8_t(i * 7);
      vr::log::info("samples %u, ring %u%% full, %s", unsigned(n),
                    unsigned(uint64_t(n < kRingSamples ? n : kRingSamples) * 100 / kRingSamples),
                    bad ? "check FAILED" : "check ok");
    }
    vr::delay_ms(1);
  }
}
