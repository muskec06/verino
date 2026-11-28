# 0010: NXP i.MX RT1064 as the next stand-alone family

- **Status:** proposed
- **Date:** 2026-11-28
- **Design version:** 0.4
- **Phase / task:** Phase C / C-65
- **Affects:** design document → the list of supported families; no decision in `docs/design/decisions.yaml` is changed

## What the design says

Verino supports ESP32 (ESP-IDF) and STM32 (STM32Cube, stand-alone or CubeMX mode). Other families are
deferred; Zephyr is deferred.

## What we need instead

A third family: NXP i.MX RT1060/1064 (Cortex-M7), starting with the MIMXRT1064-EVK. Backend
`src/backends/mcuxpresso.cpp` on the MCUXpresso SDK (mcux-sdk, BSD-3-Clause), RAM-linked for simulation and
FlexSPI-NOR-linked for hardware, a `chipdata/` entry and pin data from NXP's SVD, and the same examples
(`timer`, `analog`, `weather` ...) with an `mimxrt1064_evk` env each.

## Why

The user wants an NXP part that Renode already models. Renode 1.17 ships `mimxrt1064_evk.repl` (LPUART x8,
GPIO, GPT, PWM, ADC, LPSPI, FlexSPI, ENET); the other NXP platforms (Kinetis K64F: UART only, S32K1xx, LPC2294)
are too thin or too far from Verino's users. Simora's spike (`spikes/imxrt1064`, S2-55) already runs a
program from the SDK's startup file and linker script, with exact SysTick timing, LPUART output, GPIO latch,
GPT and ADC conversions.

## Impact

- New backend and build glue; PlatformIO's `nxpimxrt` platform offers only Zephyr and Mbed, so the SoC
  files are vendored under `chipdata/nxp/` (device header, startup and linker script: component "SDK_Device" of
  mcux-sdk, BSD-3-Clause per file and in the SDK's content register; CMSIS Core, Apache-2.0). The SDK repository
  as a whole is under NXP's own software licence, so nothing else from it is copied.
- Renode has no LPI2C and no eDMA model: Simora needs an LPI2C model before I2C examples run, and the UART
  and SPI paths stay polled or interrupt driven at first.
- Hardware facts (clock tree, boot header, pin mux) come from NXP's SDK and the reference manual; anything
  not found there is asked, not invented (AGENTS.md case 1).

## Questions for the design session

Is a third family wanted before the first public release, or after? The work is several sessions.
