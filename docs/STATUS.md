# Status

<!-- Rewritten by the coding session at the end of every session (/handoff). Keep under ~80 lines. -->

- **Design version:** 0.4
- **Phase:** C — sim level (via Simora), rig, loose ends
- **Current task:** phase C: C-65 (i.MX RT1064, change note 0010) examples done in Renode, hardware check (step 7) is the user's; C-01/02, C-03, C-13..C-21, C-23 done; the Arduino-ESP32 review items are in; open C-12 SSD1306 font, C-16b, C-18b, C-19b, C-20b (STM32 and Simora-dependent follow-ups), C-22 launch text at publishing; A-12, B-12, C-04 wait for hardware
- **Last updated:** 2026-11-28

## Done since last design sync

- A-01: repository rebuilt for design v0.4 (AGENTS.md, CLAUDE.md, skills, design check, template, CI).
- A-02: native backend (`src/backends/native.cpp`) with test hooks in `src/verino_native.h`: simulated clock
  and pins, interrupt edges, log capture, fatal handler, I2C replay script. `tests/native`: 4 suites, 28 tests,
  ASan + UBSan, CI job `native`. BME280 driver tested against an independent model.
- `vr::format` rewritten: width, zero padding, `%X`, `%.Ns`; fixed INT_MIN and NaN undefined behaviour.
- A-03: `vr::Spi`/`SpiDevice`, `vr::Uart` (`read_line` non-blocking); bus descriptors in `pins.h` carry the pins
  (the solver's I2C pins were ignored before); STM32 pin AF table generated from stm32-data; CubeMX handle tables
  indexed by peripheral number; `examples/buses`, `tests/cubemx_f411`; native tests 38.
- A-04: `chipdata/families.json` drives `tools/verino_pre.py` (series → HAL header, stand-alone lines, board clock
  and console); generated `vr_hal.h`; unsupported stand-alone chips stop with an `#error` naming CubeMX mode;
  missing pre-script is a clear build error. Fixed: Nucleo-F411RE has no 25 MHz crystal (now HSI, with HSE→HSI
  fallback); CubeMX-mode SPI clock and EXTI registers now work on G0/L4. `tests/families` in CI.
- A-05: `tools/ioc.py` reads a `.ioc` and writes `pins.h`, `verino_ioc.[ch]` and two lines in `main.c`; `init`
  turns a CubeMX/CubeIDE project into a PlatformIO project that keeps CubeMX's HAL config, clock, startup and system
  file. Checked on a real CubeMX 6.3 project (traffic_card, STM32L152): builds, 19 444 B. Found and handled there:
  HAL tick on TIM6 (micros now from DWT), USART RX by DMA in user code and USARTs without NVIC interrupt (masks in
  the generated header; Verino's HAL callbacks only when needed, opt-out macros), PA13 used as GPIO (SWD warning).
- A-14 (from the hardware-features review): `vr::NoIrq`; STM32 EXTI line ownership and both edges per pin.
- Design document: new section "Hardware features" (ADC, DAC, PWM, counters, timers, DMA, interrupts) from
  ESP-IDF `soc_caps.h` and stm32-data; Phase B scope and the roadmap updated; `docs/plan/phase-b.md`.
- A-06: pin solver writes SPI/UART/I2C bus descriptors and the checker's own signal names (the old check file had an
  empty function for SPI/UART roles, which espins-cli would reject); IO_MUX pins first (VSPI 18/23/19, UART2 17/16 on
  ESP32; FSPI 12/11/13, UART1 17/18 on S3); scarce pins solved first; incomplete buses fail early. CI runs espins-cli.
- A-07: FreeRTOS bus mutexes (ESP32 SPI; STM32 CubeMX I2C/SPI/log), RTOS-aware `delay_ms`; `ioc.py` puts the call
  into the default task when the .ioc has FreeRTOS (before, the app would have run before `osKernelStart` and the
  kernel would never start); `examples/rtos`; FreeRTOS CubeMX build check.
- A-08: the verino skill run end to end from the template on ESP32-S3 (dry run, then `tests/e2e/run.sh` in CI):
  pins solved by the pre-script, template CMakeLists.txt (PROJECT_VER), native test env, `VR_SELFTEST` lines.
- A-09: verino-drivers repository (local, not published): bme280, ssd1306, lis3dh (ST C driver + 60-line
  wrapper), `index.json`, independent chip models + 14 host tests, `tests/hw/run.sh` builds every example for
  ESP32-DevKitC and BlackPill and writes sizes into `library.json`. `tools/drivers.py` (list, search, info, fetch,
  sync, index, check); `drivers:` in verino.yaml, `pio run -t drivers`, stamped vendored copies that are not
  overwritten after local changes. BME280 via Arduino compat moved to phase B (change note 0006).
- A-10: `tools/harvest.py` (Arduino index + PlatformIO popularity → licence from the archives → one source per
  chip → `harvest/PLAN.md`, 41 chips). Found on the way: SparkFun Si7021's LICENSE says MIT but its .cpp carries a
  GPL notice, so it is rejected. 21 chips at `build` in verino-drivers (8 I2C sensor families, 2 SPI thermocouple
  converters, ADC/DAC/PWM/IO expanders, RTC), 93 host tests against independent models, every driver
  mutation-checked; Sensirion drivers share a `sensirion-i2c` support library (`drivers.py` resolves `requires`).
  Core: `vr::I2c::read` / `I2cDevice::read`.
- A-11: `bench/size/` + `run.py` + `size.yml` (every tag, on demand). Same weather app: BlackPill Verino
  14 332 B / Arduino 39 376 B / CubeMX + HAL 31 628 B; ESP32 Verino 173 679 B / Arduino 309 117 B. Blink
  (fixed cost): Verino 7 004 B vs bare HAL 3 364 B on STM32 (log UART + formatter ~2.3 KB), 153 383 B vs plain
  ESP-IDF 150 311 B on ESP32. The old README numbers (Verino 11 968 B) were from before A-03..A-14.
- A-13: ESP32 on espressif32 8.0.0 (ESP-IDF 6.1), change note 0007. Everything builds; the pin checker file
  moved to `.pio/verino/<env>/` because the new platform recreates the build folder. IDF 6.1 makes ESP32
  builds 16-18 KB smaller (weather 173 711 → 157 555 B). Correction: the first measurement (+4.5 KB) ran
  with sdkconfig files generated by IDF 5.5; the measuring scripts now delete them first.
- A-12 kit: `tools/hwcheck.py` + `examples/weather/hwcheck.yaml` + `docs/hw-check.md`; Core `VR_I2C_TRACE`
  (every I2C transaction logged as a replay-script line, long ones cut into `VR_I2C+` pieces; the native
  `native_trace` env checks the round trip). Off by default: weather stays 14 356 B; on: +560 B. The weather
  app logs `button: page N` (+24 B; the Arduino and CubeMX apps got the same line for a fair benchmark).
- B-01: `vr::AnalogIn` (ESP32 esp_adc + eFuse calibration, STM32 ADC1 + VREFINT calibration, native
  simulation), ADC inputs generated from stm32-data, `examples/analog` on three boards.
- B-02: `vr::AnalogIn` in CubeMX mode on the generated ADC handles; `tools/ioc.py` exports ADC pins and keeps
  ADCs in continuous/scan/DMA mode for user code. Factory VREFINT calibration confirmed on F4, G0, L4, L1.
- B-03: `vr::Pwm` (STM32 TIM channels from stm32-data with per-frequency timer choice, ESP32 LEDC, native
  timers). `examples/analog` drives an LED and a servo from a pot: 10 844 B BlackPill, 148 951 B ESP32.
- B-04: `vr::Counter` / `vr::Encoder` (STM32 timers in external clock and encoder mode, ESP32 PCNT, native
  `pulses` / `quadrature`). `examples/knob`: 11 052 B BlackPill, 147 571 B ESP32. Timer sharing costs
  `examples/analog` 128 B (10 972 B).
- B-05: `vr::Timer` (ESP32 gptimer, STM32 timer update interrupt, native timers on the simulated clock).
  `examples/timer`: 8 392 B BlackPill, 143 131 B ESP32. Phase B costs a program that uses none of it 88 B
  (weather 14 444 B, was 14 820 B before the fix); `examples/analog` 10 956 B, `examples/knob` 11 084 B.
- B-06: `vr::AnalogOut` (ESP32/S2 DAC; compile-time error on chips without one, checked on F411 and S3).
  `examples/dac` on ESP32 and ESP32-S2. Weather unchanged: 14 444 B BlackPill, 157 555 B ESP32.
- B-07: `chipdata/caps/` from ESP-IDF 6.1.0 and stm32-data (`tools/update_caps.py`); the ESP32 pin solver
  checks pwm / dac / counter / encoder roles against it; `tests/test_caps.py` holds the backends to it. pytest 112.
- B-08a: STM32 DMA route tables from stm32-data; SPI transfers of 32+ bytes by polled DMA, shorter ones by a
  register loop that replaced the HAL SPI calls (SPI programs ~0.8 KB smaller). Not run on silicon yet:
  `docs/hw-check.md` lists it with the other unrun Phase B features.
- B-08b: STM32 UART receive by circular DMA (no interrupt per byte), 256-byte ring; RXNE interrupt as fallback.
- B-08c: `vr::AnalogStream` (STM32 timer-triggered ADC1 + circular DMA, ESP32 adc_continuous, native on the
  simulated clock); `examples/stream` 10 576 B BlackPill, 150 287 B ESP32. B-08 done.
- Renode: `tests/renode` (CI job `renode`) runs the STM32 SPI register loop, UART RXNE receive and Timer on
  Renode 1.15.3's STM32F4 model, 8/8; DMA and ADC are not modeled there. Switches `VR_SPI_DMA_MIN`, `VR_UART_RX_DMA`.
- B-10: CubeMX mode `vr::Pwm` (duty on a CubeMX PWM channel, CubeMX's frequency) and `vr::Encoder` (CubeMX
  encoder mode) from the timer tables `tools/ioc.py` now writes.
- B-09: Arduino layer (`custom_verino_arduino = yes`); Adafruit BME280 unchanged on BlackPill, Nucleo and ESP32,
  6 native tests against a register-file BME280 with the model's values. Phase B tasks all done.
- Phase B review (`docs/plan/phase-b-review.md`): pinpicker built (B-11), IO_MUX rule above 40 MHz in the
  solver, `library.json` export fixed (Espressif chip data had been left out). Open: A-12, B-12 (hardware).
- Size re-run 2026-11-20 (comparison doc update): weather BlackPill 14 444 B (2.7x smaller than Arduino), ESP32
  157 611 B (51 % of Arduino core 3.x). Found and fixed an ESP32 RAM regression: backend tables had lost constant
  initialization, so unused `g_spi`/`g_stream` stayed in RAM (-1 144 B). `--max-growth` now checks RAM too.
- Phase C planned (D-049): emulator, device models and scenario runner go to a separate product repository
  (Simora, codename), designed in its `docs/design.md` with lessons from this repository; Verino keeps the `sim`
  level (reads `report.json`), the rig and `tests/renode`.
- Core log messages and the example are English (D-023). `Pin` and `I2c` are non-copyable (AutoBegin keeps their address).

- C-65 NXP i.MX RT1064 (change note 0010, proposed): `mcuxpresso` backend (GPIO and pin interrupts, Timer, Uart, AnalogIn,
  Spi, I2c, Pwm on FlexPWM, Can on FlexCAN, software Counter/Encoder, WDOG1 watchdog and SRC reset reason) and the
  examples timer, button, gps, pot, weather, sdlog, arduino_bme280, buses, analog, modbus, watchdog, knob, can pass in
  Renode on `mimxrt1064_evk` with failing twins; the driver spikes (20 of 22 drivers) too. Simora supplies the models
  Renode lacks (LPI2C, FlexPWM, WDOG1+SRC, FlexCAN). Fixed on the way: the vendored startup never zeroed `.bss`
  (`__STARTUP_CLEAR_BSS` is now defined). Not done: settings (FlexSPI flash), rtos (no FreeRTOS port), stream (needs a
  faster timer than Renode's 32 kHz GPT), pad mux and pull configuration, clock tree. Every pad, channel and clock
  table in the backend is from the Teensy 4 core, the SDK or memory and is NOT checked against the RT1064 manual.

## Measurements (examples/weather, flash)

| Board | A-01 | A-02 | A-03 | Note |
|---|---|---|---|---|
| BlackPill F411 | 12 276 B | 12 708 B | 13 668 B | A-03: AF table + pin routing |
| BlackPill F411, CubeMX mode | — | — | 12 936 B | `tests/cubemx_f411` |
| Nucleo-F411RE / G071 CubeMX / L476 CubeMX | — | — | 13 956 / 14 196 / 9 456 B | `tests/families` app (all peripherals), A-04 |
| BlackPill CubeMX fixture (A-05, with USART1 IRQ + EXTI) | — | — | 14 324 B | generated by `tools/ioc.py` |
| BlackPill CubeMX + FreeRTOS (A-07) / ESP32 examples/rtos | — | — | 13 548 B / 177 535 B | kernel included / ESP-IDF |
| weather on BlackPill after A-14 / A-08 | — | — | 14 220 / 14 324 B | EXTI ownership + message ~550 B; VR_SELFTEST 76 B |
| e2e greenhouse, ESP32-S3 (A-08) | — | — | 197 683 B | template flow, no Wi-Fi code yet |
| Driver examples (A-09), BlackPill / ESP32: bme280, lis3dh, ssd1306 | — | — | 12 440 / 168 775, 12 344 / 168 695, 9 656 / 168 215 B | whole `examples/basic` |
| ESP32 (esp32dev) | 172 855 B | 173 179 B | 173 339 B | |
| weather 2026-11-20 (IDF 6.1), BlackPill / ESP32 | — | — | 14 444 / 157 611 B | RAM 1 992 / 14 616 B |
| weather 2026-11-28, i.MX RT1064 EVK | — | — | 7 508 B | RAM-link build, `pio run` Flash line |

## Change notes awaiting review

- 0010 NXP i.MX RT1064 family (proposed, 2026-11-28). 0001–0007 are incorporated into the design document.

## Open questions for the design session

- None.

## Risks / blockers

- i.MX RT1064: the backend has never run on a board. Unchecked: ADC/PWM pad tables, I2C/SPI/PWM/CAN root clocks (60 or 150 MHz
  assumed), CCM gates, the LPI2C timing formula, SRSR bit for a software restart, EVK pin choices in `pins.h`.

- verino-drivers exists only locally. Verino CI (e2e job) and verino-drivers CI each check out the other
  repository, so both have to be published together; publishing needs the user's yes.

- `espins-cli check` has not been run yet: installing it is refused in this environment; CI runs it (blocking on
  `Error:` lines). The rules it errors on were read from its source and are covered by tests.
- PlatformIO did not pick up `examples/weather/lib/*` automatically when Verino is linked with `symlink://../..`;
  the example lists the drivers in `lib_deps`. Re-check with a normal user project (A-08).
- A PlatformIO project inside the Verino tree needs its workspace outside the tree (see `tests/native/platformio.ini`).
- Prototype code has only been compiled and host-tested, never run on hardware (A-12). SPI/UART on STM32 and
  ESP32 are untested on hardware; the STM32 UART RX interrupt path especially needs the A-12 check.
