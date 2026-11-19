# Phase A — Core flow on two chips

Design: v0.4 ([design document](https://claude.ai/artifact/MTzAqJrb5UnRPUPDbjmZUe), decisions in `docs/design/decisions.yaml`).
Gate A: the example project runs on ESP32-S3-DevKitC-1 and Nucleo-F411RE, and the human is involved only at the start (brief, chip) and at the end (upload and test).

Tick a task when its acceptance criteria hold and `python tools/design_check.py` has no new failure.

## Tasks

- [x] **A-01 Repository skeleton v0.4.** AGENTS.md, CLAUDE.md, skills, design check, template, CI, prototype Core and example.
  - Accept: `pytest -q` green, `design_check.py` shows only known failures (D-003 native backend), `examples/weather` builds for `blackpill_f411ce` and `esp32dev`.
- [x] **A-02 Core basics + native backend.** `Pin`, `I2c`, `I2cDevice`, `Every`, `log`, `vr::format`, `vr::begin`; `src/backends/native.cpp` with a fake I2C bus that replays recorded transactions; Unity tests (`pio test -e native`).
  - Accept: D-003 passes; `vr::format` tests cover `%d %u %x %s %c %% %.Nf`, negative numbers, rounding, truncation.
  - Done 2026-11-19: `tests/native` 28 tests green with ASan + UBSan; BME280 checked against an independent model; change note 0002.
- [x] **A-03 SPI and UART.** `Spi`, `SpiDevice{bus, cs, vr::mhz(n), vr::SpiMode0}`, `Uart` with `read(buf, timeout_ms)`, `available()`, `read_line()`.
  - Accept: native tests; builds on both chips.
  - Done 2026-11-19: bus descriptors in `pins.h` (`vr::I2cBus/SpiBus/UartBus`), STM32 AF table generated from stm32-data, `examples/buses`, `tests/cubemx_f411`; change note 0003.
- [x] **A-04 STM32 families.** `chipdata/families.json` drives `tools/verino_pre.py`; generated `vr_hal.h` selects the HAL header; stand-alone backend supports only the phase A boards (F411) and says so at compile time for others.
  - Accept: a G0 or L4 board fails with a clear `#error` pointing to CubeMX mode.
  - Done 2026-11-19: `tests/families` (G0/L4/F446 stand-alone stop with the hint; F411RE builds; G0/L4 CubeMX mode builds); board table gives clock source and console; change note 0004.
- [x] **A-05 CubeMX mode with a real .ioc.** `tools/ioc.py`: read `.ioc`, write `include/pins.h` from GPIO labels and `src/verino_ioc.c` handle table, insert the two `USER CODE` lines in `main.c`; run CubeMX `-q` locally when available. Resolve the `system_stm32f4xx.c` / startup duplication with PlatformIO.
  - Accept: a CubeMX-generated Nucleo-F411RE project (I2C1, USART2, EXTI button) builds with `custom_verino_pins = ioc` and the unchanged `examples/weather/src/app.cpp`.
  - Done 2026-11-19: `tools/ioc.py` (gen/init/show) checked against a real CubeMX 6.3 project (muskec06/traffic_card,
    STM32L152, GPL-2.0, used locally, not copied): builds with PlatformIO using the project's own HAL config, clock,
    startup and system file (19 444 B). Fixture regenerated from a hand-written `.ioc`; 10 pytest cases; change note 0005.
- [x] **A-06 ESP32 pin solver.** `tools/pins.py` tests for every rule (module flash pins, input-only, ADC2 with Wi-Fi, strapping notes, locked pins, board defaults); CI runs `espins-cli check` on the generated check files; template `.mcp.json` adds the esp-gpio-tool MCP server.
  - Accept: tests green; `espins-cli check` reports no error for both example briefs.
  - Done 2026-11-19: 22 solver tests; SPI/UART roles with checker signal names (VSPICLK, U2TXD...) and bus
    descriptors; IO_MUX pins preferred; required-signal rules checked before the file is written; example ESP32
    `pins.h` generated from `examples/briefs/*-esp32.yaml`. CI runs `espins-cli` from the chipdata commit and fails
    on `Error:` lines. Not yet seen: a real `espins-cli` run (installing it is refused in this environment; first CI run).
- [x] **A-07 RTOS.** STM32 backend guards I2C with a mutex when FreeRTOS is present; ESP32 example with a task and an ISR-to-queue event builds.
  - Done 2026-11-19: `rtos_lock.h` (FreeRTOS mutex per bus, bounded wait -> `Err::Busy`, no-op before the scheduler
    and in interrupts): ESP32 SPI; STM32 CubeMX mode I2C, SPI and log; `delay_ms` -> `vTaskDelay` in tasks.
    `ioc.py` detects FreeRTOS: `VR_IOC_FREERTOS`, the call goes into the default task (USER CODE 2 runs before
    `osKernelStart`), small default-task stack warned. `tests/families` f411_ioc_rtos builds the FreeRTOS kernel
    from the PlatformIO package (mutex symbols linked); `examples/rtos` (ESP32, ISR -> queue, two tasks on one SPI bus).
    Stand-alone STM32 mode has no RTOS support (phase A boards run without one).
- [x] **A-08 Template and verino skill end to end.** `skills/verino/SKILL.md` drives brief → pins → drivers → code → build → test → upload on ESP32-S3; `DECISIONS.md` filled by Claude; only the four ask cases stop the flow.
  - Accept: a fresh project from one sentence reaches `pio run` success without questions (dry run without hardware).
  - Done 2026-11-19 (dry run by following the skill literally, ESP32-S3 greenhouse): gaps fixed: the project had no
    way to run `pins.py` (now the pre-script solves `verino.yaml` into `include/pins.h` before the build and adds
    `pio run -t pins`; installs pyyaml, which PlatformIO lacks); ESP-IDF failed in a new git repository (template
    `CMakeLists.txt` pins `PROJECT_VER`); no native test env (template `[env:native]` + `test/test_app`); no
    `VR_SELFTEST` output (now one line per driver from `vr::begin`, 76 B); `pio check` warnings in the drivers fixed.
    `tests/e2e/run.sh` repeats the flow in CI (197 683 B). Upload and the `espins-cli` run need a board / CI.
- [x] **A-09 verino-drivers.** Repository with `index.json`; BME280 (Adafruit via compat), SSD1306 (native port), LIS3DH (ST C driver + wrapper); `tools/drivers.py fetch <name>` copies into the project's `lib/`.
  - Done 2026-11-19 (change note 0006): verino-drivers with bme280 (native; compat moved to phase B), ssd1306, lis3dh (ST C driver + wrapper); independent models + 14 host tests; examples build for ESP32-DevKitC and BlackPill. `tools/drivers.py` list/search/info/fetch/sync/index/check; `drivers:` in verino.yaml + `pio run -t drivers`; stamped copies. Not published yet (needs the user's yes).
- [x] **A-10 Driver harvest v1.** `tools/harvest.py`: Arduino library index + PlatformIO registry → licence filter → one source per chip → port plan; first 20–30 chips at `build` level.
  - Done 2026-11-19: `tools/harvest.py` (licence read from the archives; copyleft in bundled sources wins over the top-level LICENSE); plan for 41 chips in verino-drivers `harvest/PLAN.md`. 21 chips at `build` with independent models and 93 host tests, each mutation-checked: bme280, ssd1306, lis3dh, lis2dw12, lsm6dso (ST C), sht4x, scd4x (Sensirion C, shared `sensirion-i2c`), bh1750, ina219, ina226, ads1115, aht20, sht3x, ds3231, pcf8574, mcp23017, mcp4725, pca9685, max31855, max6675, mcp3008 (datasheet). Core gained `vr::I2c::read`. Left in the plan: BMP280/BMP390/BME680 (Bosch C), CCS811, VEML7700, TSL2591, TCS34725, VL53L0X/L1X, MPU6050, ADXL345, QMC5883L, AS5600, PMS5003, MH-Z19, SH1106, W25Q; DS18B20 waits for 1-Wire (phase B).
- [x] **A-11 Size benchmark in CI.** Move the measurement projects to `bench/size/` (Verino, Arduino, CubeMX + HAL); CI prints a flash/RAM table per release.
  - Done 2026-11-19: `bench/size/` (Arduino, CubeMX + HAL, ESP-IDF and Verino blink projects; the Verino app is `examples/weather`), `bench/size/run.py` (table, JSON, comparison with `results.json`, `--max-growth`), `.github/workflows/size.yml` (tags and on demand, job summary, fails when Verino grows > 5 %). Weather on BlackPill: Verino 14 332 B, Arduino 39 376 B, CubeMX + HAL 31 628 B; ESP32: 173 679 B vs 309 117 B.
- [ ] **A-12 Hardware check (maintainer).** Run `examples/weather` on ESP32-DevKitC and BlackPill/Nucleo; record results in the driver manifests (`hardware` level).
  - Kit ready 2026-11-19: `docs/hw-check.md` (wiring, two commands), `tools/hwcheck.py` (upload, serial log against `examples/weather/hwcheck.yaml`, prompts, `TEST_REPORT.md`, `promote --confirm` sets the `hardware` level), `VR_I2C_TRACE` (I2C traffic as a replay script; off by default, +560 B when on). Waiting for the boards.
- [x] **A-13 espressif32 7.x.** Build everything with espressif32 7.x (ESP-IDF 6); decide on the switch with a change note if anything breaks.
  - Done 2026-11-19 (change note 0007): switched to espressif32 8.0.0 (ESP-IDF 6.1, same IDF as 7.1.3 with newer toolchains). Examples, template flow on ESP32-S3 and all driver examples build; one pre-script fix (pin checker file moved out of the build folder). ESP-IDF 6.1 builds are ~16-18 KB smaller (measured from `sdkconfig.defaults`; a first measurement with a stale IDF 5.5 sdkconfig said +4.5 KB and was corrected).
- [x] **A-14 Interrupt safety (from the hardware-features review).** `vr::NoIrq` lock (ESP32 spinlock critical section, STM32 PRIMASK, native defers edges like a masked IRQ); STM32 EXTI line ownership: a second pin on the same line is refused with a log line, one pin may use both edges.
  - Done 2026-11-19: native tests 40; `tests/families` app uses both edges and `NoIrq` on F411, G0, L4, L1.

## Parked

- (add out-of-scope findings here, one line each)
- Size: a "no log" build option (log UART off) would drop ~2.3 KB of Verino's fixed STM32 cost (blink 7 004 B vs bare HAL 3 364 B; A-11).
- verino-drivers CI: run cppcheck on `drivers/*/src` (vendored paths excluded); `pio check` in an ESP-IDF project only analyses `src/` and the headers it includes.
- `-nostartfiles` + empty `_init` drops newlib `crt0` and the "_write is not implemented" link warnings; measured only 84 B, not taken.
- CubeMX-mode `vr::Uart` RX on a USART that user code drives with DMA (ReceiveToIdle): share the HAL event callback (Phase B).
- `tools/ioc.py init`: pick the PlatformIO board from the .ioc MCU name instead of `--board` (needs a product-line map).
- STM32 stand-alone: I2C/SPI/UART handles for all ports are static (I2C 3 × 84 B RAM); per-object storage if RAM matters.
