# 0006: Driver repository, fetch tool and `drivers:` in verino.yaml

- **Status:** incorporated (design document v0.4 updated 2026-11-19, "Sürücü deposu" section; decision D-033)
- **Date:** 2026-11-19
- **Design version:** 0.4
- **Phase / task:** Phase A / A-09
- **Affects:** design document → "Drivers", "Host tests"; decisions D-009, D-033 in `docs/design/decisions.yaml`

## What the design says

- `verino-drivers` with `index.json`; BME280 through the Arduino compat layer (Adafruit), SSD1306 as a native
  port, LIS3DH as ST's C driver with a wrapper; `tools/drivers.py fetch <name>` copies into `lib/`.

## What we did instead, and what we added

1. **BME280 stays native.** The compat path needs `arduino_compat.h` with `TwoWire`, `SPIClass` and Adafruit
   BusIO/Unified Sensor underneath; that is the "full Arduino compat" item of phase B. The native BME280 driver
   already has a host test against an independent model, so it moves as it is. The compat path is shown in phase B
   with its first Adafruit driver.
2. **LIS3DH from ST's C driver.** `src/st/` is an unchanged copy (BSD-3-Clause, `LICENSE` and `UPSTREAM_COMMIT`
   next to it); the wrapper (60 lines) connects its callbacks to `vr::I2cDevice` and sets the auto-increment bit for
   multi-byte transfers. The whole ST API stays usable through `ctx()`. Example on BlackPill: 12 344 B flash, smaller
   than the BME280 example: unused ST functions are dropped by the linker.
3. **`drivers:` in verino.yaml** (a list of names). The build stops while a listed driver is missing from `lib/`
   and names the command; `pio run -t drivers` copies them (`tools/drivers.py sync` from the installed library).
   A fetch never runs during a normal build: no network in builds.
4. **Vendored copies are stamped.** `lib/<name>/.verino-driver.json`: version, repository, commit, SHA-256 of every
   file. A later fetch refuses to overwrite a copy that was changed in the project (`--force` overwrites); a folder
   the tool did not write is never replaced silently.
5. **Rules in code.** `drivers.py check <repo>` enforces the four mandatory rules (manifest fields and `verino`
   dependency, no SDK calls outside `verino.vendored` paths unless `verino.sdk` names one SDK, `examples/basic`,
   permissive licences with a `LICENSE` file when there is more than one) and that `index.json` is current;
   `drivers.py index` rewrites it. A non-permissive licence needs `--accept-licence` (ask case 4).
6. **Driver tests live with the drivers.** verino-drivers has `tests/models/<chip>.py` (independent models that write
   `expected.h`; CI runs them with `--check`), `tests/native` (14 tests) and `tests/hw/run.sh` (examples/basic for
   ESP32-DevKitC and BlackPill; `--write` puts flash/RAM into `library.json`). The BME280 test left the Verino
   repository; Verino keeps the Core tests (35) and the e2e flow, which now fetches drivers.

## Impact

- New: `tools/drivers.py`, `tests/test_drivers.py`, `drivers` target in `tools/verino_pre.py` (and the template copy).
- `examples/weather/lib/*` are now stamped copies fetched from verino-drivers.
- CI: the e2e job checks out `muskec06/verino-drivers`; verino-drivers CI checks out `muskec06/verino`. Both
  repositories must be published together.
- SSD1306 host test: rendering against an independent GDDRAM model; the init sequence is recorded, not derived.

## Questions for the design session

- None.
