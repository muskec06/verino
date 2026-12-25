# 0032: ESP32 on espressif32 9.0.0 (ESP-IDF 6.1.1)

- **Status:** applied-pending-review
- **Date:** 2026-12-25
- **Design version:** 0.4
- **Phase / task:** Simora 21/03 (the ESP32-C5)
- **Affects:** every ESP32 build

## What changed

`platform = espressif32@9.0.0` in the template, the examples, the size benchmark and verino-drivers `tests/hw`.

## Why

1. **The ESP32-C5 needs it.** 9.0.0 is the first version of the platform with C5 (and H2) boards and a builder that knows them.
2. **Two versions side by side break builds.** When PlatformIO installs a second version of a package, the newer one takes the plain
   folder name (`framework-espidf`) and the older one is renamed. CMake has written the old path into every project that was built before,
   and the next build stops with "Multiple ways to build the same target". So all chips move together.
3. **What comes with it:** ESP-IDF 6.1.0 → 6.1.1, the GCC 15.2 toolchains, Arduino-ESP32 3.3 → 4.0 (only for projects with `framework = arduino`).

## Impact

- D-005 updated. No library code changed. The Arduino examples build with core 4.0 as they are.
- A project that was built with 8.0.0: delete `.pio` and `sdkconfig.<env>` once.

## Questions for the design session

- None.
