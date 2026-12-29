# 0037: Nuvoton NuMicro M031/M032 as a stand-alone family

- **Status:** proposed
- **Date:** 2026-12-29
- **Design version:** 0.4
- **Phase / task:** Phase C, asked by the owner
- **Affects:** design document → the list of supported families; no decision in `docs/design/decisions.yaml` is changed

## What the design says

Verino supports ESP32 (ESP-IDF) and STM32 (STM32Cube). 0010 and 0022 proposed i.MX RT and nRF52840.

## What we need instead

A fifth family: Nuvoton's M031 and M032 (Cortex-M0, 48 MHz), starting with the NuMaker-M032SE. Backend `src/backends/numicro.cpp` on the registers. First
slice: clock, `millis`/`micros`, delays, logging, `Pin` with interrupts, `Uart`, `Timer`. Later: `I2c`, `Spi`, `AnalogIn`, `Pwm`, settings, watchdog, sleep.

## Why

The owner wants low-cost parts that a local distributor stocks; Simora runs firmware for the series.

## Impact

- PlatformIO has no platform for Nuvoton. Ours is in `tools/platformio/numicro` (Apache-2.0; the owner's Simora has the same): toolchain, link, boards; no upload yet.
  A project names its folder (`platform = symlink://...`). Without a `framework` line `tools/verino_pre.py` takes Nuvoton's headers, startup file and linker
  script from `chipdata/nuvoton/` (Apache-2.0, by commit); with `framework = stddriver` it builds Nuvoton's own library instead, without Verino.
- The clock is the internal 48 MHz oscillator, no crystal. Its tolerance (data sheet) is that of the baud rates and of `millis()`.
- The pins have no pull resistors to switch on. `InputPullup` is the quasi-bidirectional mode with its weak pull-up; `InputPulldown` returns `Err::Invalid` with a
  log line; `OpenDrain` needs a resistor on the board.
- The chip resets its output latches to 1. `Pin::begin()` makes a new output low, as on the other chips.
- The Cortex-M0 has no divide instruction and no FPU: `micros()` multiplies instead of dividing; `%f` in a log line brings the software floating point with it.
- `Uart` keeps its receive rings (256 bytes for each UART of the part) only in programs that open one.
- `vr::Timer`: four, 1 Hz to 100 kHz. Pin interrupts: eight pins at a time.
- A header for what is missing (`verino_settings.h`, `verino_watchdog.h`, `verino_sleep.h`, `verino_net.h`, `verino_rtos.h`) stops the build with a message; a bus class
  that is missing does not link.
- Checked in Simora only (`timer`, `button`, `gps`, each with a twin that must fail), not on a board.

## Questions for the design session

- Is `tools/platformio/` the right place for a platform of our own, and how does a user's project get it?
