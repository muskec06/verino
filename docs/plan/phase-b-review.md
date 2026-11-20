# Phase B review (gate B), 20 Nov 2026

Checked against the design document v0.4, "Phase B scope" (four items) and "Hardware features", and against
`docs/plan/phase-b.md`. Every task builds for BlackPill, Nucleo-F411RE and ESP32 and has host tests; CI runs
native (64 + 1 + 6 tests), pytest (125), design check (44 decisions), families, CubeMX fixture, Renode, size.

## Scope items

| # | Design scope | Status | Evidence |
|---|---|---|---|
| 1 | `AnalogIn`, `Pwm`, `Counter` / `Encoder`, `Timer`, `AnalogOut` with a compile-time check | done | B-01, B-03..B-06; examples `analog`, `knob`, `timer`, `dac`; `f411_no_dac` must fail |
| 2 | Capability table from `soc_caps.h` and stm32-data; AF generator with ADC and timer channels; solver shares PWM / counter resources; `ioc.py` exports ADC and timer handles | done | B-07 (`chipdata/caps`, `tests/test_caps.py`), B-02, B-10 |
| 3 | DMA stream table; DMA for SPI; `AnalogStream`; UART DMA + idle | done, idle deferred | B-08a..c; idle-line detection deferred to the first frame driver (D-042) |
| 4a | pinpicker web tool | done in the review | B-11 (`tools/pinpicker.py`, `pio run -t pinpicker`) |
| 4b | Full Arduino compatibility layer; Adafruit BME280 unchanged, compared with the native driver on flash and against the same model | done | B-09; model test `native_arduino`; flash: BlackPill 20 472 B vs 12 540 B (native driver), ESP32 175 603 B vs 151 991 B |
| 4c | Harvest grows: 10+ drivers at `hardware` level | **blocked** | 21 drivers at `build` level; `hardware` needs the A-12 kit run (deferred by the maintainer) |

## Found and fixed in the review

- `library.json` left `chipdata/espressif/*.yaml` out of the export since A-01: an installed (not symlinked)
  Verino could not solve pins. Fixed; `tests/test_library_export.py` checks every data file the tools read.
- The 40 MHz SPI rule of the design (GPIO matrix limit) was only a note in `pins.h`; the solver now keeps a
  bus above 40 MHz on its IO_MUX pins and says why when it cannot.
- pinpicker (scope 4a) was missing from `phase-b.md`; added as B-11 and built.

## Open, carried into phase C

1. **A-12 hardware check** (deferred): no Phase B code has run on silicon. Renode 1.15.3 runs the STM32 SPI loop,
   UART RXNE receive and Timer (8/8); DMA paths, ADC, PWM, Counter / Encoder, DAC and every ESP32 feature wait
   for the kit (`docs/hw-check.md` lists them with the expected result).
2. **Harvest at `hardware` level** (scope 4c): needs item 1 first; then `tools/hwcheck.py promote` per driver.
3. **Newer Renode** (maintainer: later): may model SPI TX DMA, UART DMA and the F4 ADC.
4. **Design drift to fold into the design document**: the pinpicker saves `gpio:` into `verino.yaml` (the design
   says `hardware.yaml`, which the flow does not use); the Arduino layer lives in `src/arduino/` (design:
   `verino/arduino_compat.h`); BME280 in phase A became a native driver, with the Adafruit library as the layer's
   proof.

## Gate B verdict

Software scope complete except 4c, which depends on hardware. Proposal: open phase C (emulator, simulation,
rig) with its detailed design now, as the design asks, and run A-12 + 4c when the maintainer has the kit at
hand; phase C's `sim` level reduces what A-12 has to cover.
