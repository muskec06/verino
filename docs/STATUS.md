# Status

<!-- Rewritten by the coding session at the end of every session (/handoff). Keep under ~80 lines. -->

- **Design version:** 0.4
- **Phase:** A — Core flow on two chips
- **Current task:** A-04 — STM32 families
- **Last updated:** 2026-11-19

## Done since last design sync

- A-01: repository rebuilt for design v0.4 (AGENTS.md, CLAUDE.md, skills, design check, template, CI).
- A-02: native backend (`src/backends/native.cpp`) with test hooks in `src/verino_native.h`: simulated clock
  and pins, interrupt edges, log capture, fatal handler, I2C replay script. `tests/native`: 4 suites, 28 tests,
  ASan + UBSan, CI job `native`. BME280 driver tested against an independent model.
- `vr::format` rewritten: width, zero padding, `%X`, `%.Ns`; fixed INT_MIN and NaN undefined behaviour.
- A-03: `vr::Spi`/`SpiDevice`, `vr::Uart` (`read_line` non-blocking); bus descriptors in `pins.h` carry the pins
  (the solver's I2C pins were ignored before); STM32 pin AF table generated from stm32-data; CubeMX handle tables
  indexed by peripheral number; `examples/buses`, `tests/cubemx_f411`; native tests 38.
- Core log messages and the example are English (D-023). `Pin` and `I2c` are non-copyable (AutoBegin keeps their address).

## Measurements (examples/weather, flash)

| Board | A-01 | A-02 | A-03 | Note |
|---|---|---|---|---|
| BlackPill F411 | 12 276 B | 12 708 B | 13 668 B | A-03: AF table + pin routing |
| BlackPill F411, CubeMX mode | — | — | 12 936 B | `tests/cubemx_f411` |
| ESP32 (esp32dev) | 172 855 B | 173 179 B | 173 339 B | |

## Change notes awaiting review

- 0002 — native backend scope (D-012), formatter additions (D-018), `"frameworks": "*"` in library manifests.
- 0003 — bus descriptors in `pins.h`, SPI/UART API (`Uart::print`), STM32 AF data, CubeMX handle-table contract.

## Open questions for the design session

- None.

## Risks / blockers

- `espins-cli check` has not been run yet (A-06).
- PlatformIO did not pick up `examples/weather/lib/*` automatically when Verino is linked with `symlink://../..`;
  the example lists the drivers in `lib_deps`. Re-check with a normal user project (A-08).
- A PlatformIO project inside the Verino tree needs its workspace outside the tree (see `tests/native/platformio.ini`).
- Prototype code has only been compiled and host-tested, never run on hardware (A-12). SPI/UART on STM32 and
  ESP32 are untested on hardware; the STM32 UART RX interrupt path especially needs the A-12 check.
