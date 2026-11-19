# 0002: Native backend scope, formatter extensions, library manifest for native

- **Status:** incorporated (design document v0.4 updated 2026-11-19; decisions D-012, D-018, D-024, D-025)
- **Date:** 2026-11-19
- **Design version:** 0.4
- **Phase / task:** Phase A / A-02
- **Affects:** design document → sections "C++ policy", "Logging / vr::format", "Tests and emulators"; decisions D-003, D-012, D-018 in `docs/design/decisions.yaml`

## What the design says

- D-012: Core is strict — no heap, exceptions, RTTI, `virtual` bus interfaces, `std::function`, `printf` family.
- D-018: `vr::format` supports `%d %i %u %x %c %s %%` and `%.Nf`.
- D-003: a native backend exists; how tests use it is not specified.

## What we need instead

1. **D-012 scope.** The rule applies to Core headers and the hardware backends. `src/backends/native.cpp`
   is host-only test code: it may use the C++ standard library and the heap (`std::string`, `std::vector`).
   It still uses no `printf` family and no exceptions or RTTI, so the existing `absent` checks stay as they are.
2. **`vr::format` additions.** `%X`, minimum width and zero padding (`%5d`, `%02x`, `%05.1f`), precision for
   `%s` (`%.3s`), `(null)` for a null `%s`, `nan` / `inf` / `ovf` for floats outside 32 bits, no `-0.00`.
   Fixed bugs of the prototype: `INT_MIN` negation overflow (undefined behaviour), NaN cast to `uint32_t`
   (undefined behaviour). Float conversion stays single precision (about 7 significant digits).
3. **Native test hooks.** `src/verino_native.h` (namespace `vr::native`): simulated clock, `drive()` for input
   pins and interrupts, log capture, a fatal handler, and an I2C bus that replays a text script:
   `R 76 D0 > 60`, `W 76 F4 27`, `R 76 F7 > ?8`, `W 3C 00 AE = nack`. `i2c_trace()` prints what the code did in
   the same format, so a recorded trace becomes a test. Proposal for A-12: a `VR_I2C_TRACE` build flag on the
   hardware backends that logs transactions in this format, so real-hardware recordings feed native tests.
4. **Library manifests use `"frameworks": "*"`.** With an explicit list (`espidf`, `stm32cube`) PlatformIO rejects
   Verino and its drivers in a `platform = native` environment ("Framework incompatible library"), so user
   projects could not run `pio test -e native` either. Applies to `verino-drivers` manifests (A-09).

## Why

- Measured on BlackPill F411 (`examples/weather`, GCC 12.3, -Os): prototype formatter 560 B object, new one
  987 B; firmware 12 284 B → 12 708 B (+424 B). ESP32 172 855 B → 173 179 B (+324 B). The width/padding
  support is most of it; `%02x` and aligned display columns come up in almost every project.
- Mutation check: two injected BME280 driver bugs (temperature divisor, `dig_H4` decoding) both fail
  `test_bme280`, which compares the driver with an independent double-precision model
  (`tests/native/bme280_reference.py`, matches the datasheet example 25.08 °C / 100 653.27 Pa).

## Impact

- New: `src/backends/native.cpp`, `src/verino_native.h`, `tests/native/` (4 suites, 28 tests, ASan + UBSan), CI job `native`.
- PlatformIO finding: a test project inside the Verino tree must keep its workspace (`.pio`) outside the tree;
  when `.pio/libdeps` sits inside a library linked with `symlink://`, LDF drops the installed packages (Unity).
  `tests/native/platformio.ini` sets `workspace_dir = ${sysenv.HOME}/.cache/verino/tests-native`. User projects
  are not affected (Verino is not their parent directory).
- Not breaking.

## Questions for the design session

- None. Suggested decision text for D-018: "`vr::format`: `%d %i %u %x %X %c %s %%`, `%.Nf` (N ≤ 6, float
  precision), width and zero padding; no heap, no newlib printf."
