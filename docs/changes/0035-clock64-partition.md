# 0035: 64-bit clocks and `vr::Partition`

- **Status:** applied-pending-review
- **Date:** 2026-12-27
- **Design version:** 0.4
- **Phase / task:** asked for by a project that uses Verino
- **Affects:** `verino.h` (two functions), new opt-in header `verino_partition.h`

## What changed

- `uint64_t millis64()` and `uint64_t micros64()` on every chip. The ESP32 family reads `esp_timer`. The other chips extend `millis()` and `micros()` at each call
  (`src/backends/clock64.h`); no interrupt does more work than before.
- `vr::Partition{"name"}`: `read`, `write`, `erase`, `erase_all`, `size`, `sector`, `write_size` on a data partition of ESP-IDF's partition table. Native has the same
  class with flash rules (a write clears bits). On other chips the header stops the build with a message.

## Why

A recorder's time stamps turned over after 49.7 days (`millis()`) or 71.6 minutes (`micros()`), and its records had to go through ESP-IDF directly, so the code around
them had no host tests.

## Limits and choices

- On chips other than the ESP32 family one call to either function in 49 days is needed to notice a turn, as for the wall clock.
- `Partition` hides nothing of flash: no buffering, no wear levelling, no checksums. `vr::Settings` and `vr::fs` are there for that.
- App partitions are refused: they belong to the bootloader and the update.
- STM32, nRF52 and i.MX RT: no partition table; where to put such a region is the linker script's decision. Not planned until a project needs it.

## Impact

Not breaking.
