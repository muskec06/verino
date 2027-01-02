# Status

<!-- Rewritten by the coding session at the end of every session (/handoff). Keep under ~80 lines. -->

- **Design version:** 0.4
- **Phase:** C — sim level (via Simora), rig, loose ends
- **Current task:** C-67 nRF52840: `AnalogIn`, `Pwm`, W5500, pin solver done, BLE and the USB console left. Otherwise open, all
  the user's: C-65 step 7 and A-12, B-12, C-04, C-09 (hardware), C-22 launch text (at publishing)
- **Last updated:** 2026-12-23

## Done since last design sync (v0.4)

- Phase A and B tasks (A-01..A-14 but A-12, B-01..B-11): Core buses, analog, PWM, counters, timers, DMA, AnalogStream,
  CubeMX mode (`tools/ioc.py`), pin solver, chip/caps data, drivers repository, size bench, Arduino layer.
  Details in `docs/plan/phase-a.md`, `phase-b.md`, `phase-b-review.md`.
- Phase C (D-049): Simora (separate repository, 0009) holds emulator, models and runner; Verino the `sim` level.
- C-65 NXP i.MX RT1064 (change note 0010, proposed): `mcuxpresso` backend; 15 examples pass in Simora's Renode
  on `mimxrt1064_evk` with twins (`stream` added 2026-12-03: PIT interrupt per sample, 0021; Simora PIT model).
  i.MX RT `delay_ms` now waits at least the time asked and sleeps (WFI) between ticks, as on STM32 (0008); all 29
  RT scenario pairs (examples and Simora spikes) rerun. Pads are routed by every begin() (0026, NXP's pin data). Clock tables are from the Teensy 4 core and the SDK, not the manual.
- C-67 Nordic nRF52840 (0022, proposed): `src/backends/nrf52.cpp` on Nordic's device files; pins, UART, I2C, SPI, timers,
  ADC, PWM, settings, watchdog and sleep; eight examples pass in Simora on `nrf52840_dk` with twins.
- Nuvoton NuMicro M031/M032 (0037, proposed): `src/backends/numicro.cpp`, pins, `Uart`, `Timer`, `I2c`, `Spi`, W5500, analog, PWM, counters, settings, watchdog, sleep, FreeRTOS; `timer`, `button`, `gps`, `weather`, `buses`,
  `net_http`, `analog`, `stream`, `knob`, `settings`, `watchdog`, `sleep` and `rtos` pass in Simora on the NuMaker-M032SE with twins. Pin solver `tools/pins_numicro.py`. All drivers of `verino-drivers` but `ws2812` run there. Not tried on a board.
- Microchip SAM D21 (0044, proposed): `src/backends/samd21.cpp`, everything but CAN; fifteen examples and `tests/dac_zero` pass in Simora on the Arduino Zero with twins. Pin solver `tools/pins_samd21.py`.
  Not tried on a board.
- C-66 ESP32-C3: every example that the chip can run passes in Simora's QEMU (riscv32) with twins, including
  BLE (NimBLE over UART HCI), ESP-NOW, MQTT, SNTP, link loss, OTA (after a QEMU cache fix in Simora) and sleep.
- Pin solver role `input_pull` (ESP32 and STM32): an input that needs the pin's own pull resistor never lands on
  ESP32 GPIO34-39, which have none (a keypad's columns, buttons to GND); Simora uses it.
- ESP-IDF `Pin::begin()` releases its own GPIO reservation first: a second begin (file-scope pin, then a driver's
  begin) no longer logs "gpio: conflict found" (seen in Simora eval round 17 with verino-drivers tm1637/hx711).
  ESP32-S3: the same connectivity set.
- Core: `vr::Pin` OpenDrain (0011); ESP-IDF app-core idle task no longer in the task watchdog (0012);
  `vr::net::TcpServer` and `examples/net_server` (0015); STM32 `micros()` and the HAL tick stay right inside
  `vr::NoIrq` (SysTick wrap counted, caught up when interrupts come back).
- STM32F767 stand-alone (0014): Nucleo-F767ZI clock tree (216 MHz), 8 UARTs, USART3 console; I2C, SPI and
  W5500 MQTT pass in Simora.
- STM32G474 stand-alone (0023): Nucleo-G474RE at 170 MHz on the L4 paths with DMAMUX; I2C, SPI, UART, ADC, timers,
  settings, watchdog and W5500 pass in Simora; `vr::Can` on FDCAN1 to 3 with classic frames.
- STM32C071 stand-alone (0024): Nucleo-C071RB at 48 MHz on the G0 paths; the same set passes in Simora.
- FreeRTOS on stand-alone STM32, nRF52840 and i.MX RT (0028): examples/rtos passes on ten such boards in Simora.
- STM32H743 stand-alone (0027): Nucleo-H743ZI at 400 MHz; the same set and `vr::Can` pass in Simora.
- Pin solver for STM32 stand-alone boards (0013: AF tables, timer order, EXTI, F1 remaps, DAC, console pins,
  `may_be_joined`, `shared`, `morpho`); board files in `chipdata/boards/`, each naming its source.
- Arduino layer (0016, 0017): `setup()`/`loop()` sketches, `analogRead`, overridable `Print`, fixed-size `String`;
  unchanged Adafruit libraries (BME280, SSD1306, MAX31855, RTClib) pass in Simora (`arduino_*` examples).
- PSRAM and web: `examples/psram`, `web_server`, `web_client` on ESP-IDF; `VR_EXT_RAM` (0018); `verino_web.h`
  HTTP + WebSocket over vr::net, opt-in Core header (0019), `examples/web_dashboard` keeps its 1 s push with idle,
  reloading or dead peers (measured in Simora).
- STM32 `delay_ms` sleeps (0008 holds); breakout module catalog (`chipdata/modules`).
- verino-drivers: 39 drivers at `sim` level in Simora (plus the sensirion-i2c support library). New since
  2026-12-03: hx711, tm1637, keypad, hc165, tca9548a, mcp23008, mcp23s17, pca9555/tca9555, mcp23017 interrupts,
  and `quectel` 0.4.0 (Quectel EG91xN/EC200U LTE over AT: TCP, TLS and MQTT through the module, no heap; checked
  in Simora against its modem model on the ESP32 and the BlackPill, both families).
- Simora's model evaluations: most failed builds were Verino-specific; 0020 adds vr::High/Low, I2cDevice::write_read,
  a compile-time message for `!err`; the skill lists the costly mistakes (simora docs/evals/).

## Measurements (flash, `pio run`)

| Program | Board | Flash |
|---|---|---|
| weather | BlackPill F411 / ESP32 (IDF 6.1) / i.MX RT1064 EVK | 14 444 / 157 611 / 7 508 B |
| weather | nRF52840 DK | 10 030 B |
| timer / button / gps | NuMaker-M032SE (Cortex-M0, software floating point) | 9 172 / 9 180 / 9 036 B |
| weather / buses / net_http | NuMaker-M032SE | 14 396 / 10 188 / 16 184 B |
| analog / stream / knob | NuMaker-M032SE | 10 244 / 9 500 / 10 568 B |
| settings / watchdog / sleep / rtos | NuMaker-M032SE | 11 464 / 8 780 / 10 732 / 17 100 B |
| weather (2.7x smaller than Arduino on F411; ESP32 51 % of Arduino core 3.x) | bench/size, 2026-11-20 | |
| Simora workbench template (BME280 + SSD1306) | F446RE / G071RB / L432KC / F767ZI | 14 448 / 18 232 / 14 836 / 14 960 B |
| W5500 MQTT (workbench example) | F446RE / G071RB / L432KC / F767ZI | 17 888 / 22 336 / 18 828 / 19 268 B |
| Wi-Fi MQTT / BLE UART (workbench) | ESP32-C3 | 293 444 / 300 362 B |
| web_dashboard (verino_web, RAM 4 624 B on F411) | BlackPill F411 + W5500 / ESP32-C3 sim | 23 100 / 351 316 B |

## Change notes awaiting review

- Applied-pending-review: 0008 delay_ms at least, 0009 Simora, 0011 Pin OpenDrain, 0012 app-core idle watchdog,
  0013 STM32 pin solver, 0014 F767 stand-alone, 0015 TCP server, 0016 sketch entry and analogRead, 0018 external
  RAM, 0019 web server with WebSocket, 0020 Core names and diagnostics for code that LLMs write, 0021 AnalogStream
  on i.MX RT by a PIT interrupt per sample, 0023 G474 stand-alone,
  0024 C071 stand-alone,
  0025 i.MX RT pin solver, 0026 i.MX RT pads, 0027 H743 stand-alone, 0028 FreeRTOS without an SDK, 0029 counters on the ESP32-C3,
  0030 a W5500 comes back, 0031 a stuck I2C bus is freed (STM32, nRF52840, i.MX RT),
  0032 every ESP32 chip on espressif32 9.0.0 (ESP32-C5), 0036 a version for every PlatformIO platform.
- 0010 NXP i.MX RT1064 family, 0022 Nordic nRF52840 family, 0017 Arduino layer: overridable Print::write and fixed-size String,
  0038 what a driver needs (`uses`, `pins` in its manifest),
  0039 the pin solver reads the drivers of `devices:`,
  0040 one app for every chip (`APP-1` in design_check.py),
  0041 a driver is named once; the pin solver on every platform: proposed.

## Open questions for the design session

- Board files: is a Zephyr devicetree an acceptable source when ST's manual has the table only as a figure or is
  not readable here (G071RB morpho, F446RE/G071RB Arduino, F767ZI Zio)? Used so far, named in each file.
- Should the `morpho`, `shared` and `may_be_joined` board keys go into the design's board-data section?
- D-012 and the Arduino layer: exempt `src/arduino/` from the `virtual` rule (0017)?

## Risks / blockers

- Nothing has run on a board yet (A-12, B-12, C-04, C-09): every backend is compiled, host-tested and simulated.
  The `quectel` driver too: its first board run is planned on the user's ESP32 + EC200U (PMS) hardware.
- i.MX RT1064 pad, channel and clock tables are not checked against the reference manual.
- L432KC SB16/SB18 default not read (pairs kept as one signal); F767ZI D11/PA7 shared with the PHY (JP6).
- verino-drivers is local only; both CIs check out each other: publish together (user's yes); Actions blocked by
  billing (user). `espins-cli check` runs only in CI (installing it is refused here).
- design_check: ok=60, fail=1: D-012 on `src/arduino/Print.h` (virtual `Print::write`, needed by Adafruit GFX;
  change note 0017 asks the design session to exempt the opt-in Arduino layer).
