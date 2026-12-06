# Status

<!-- Rewritten by the coding session at the end of every session (/handoff). Keep under ~80 lines. -->

- **Design version:** 0.4
- **Phase:** C — sim level (via Simora), rig, loose ends
- **Current task:** phase C code work is done (C-65 i.MX RT1064 and C-66 ESP32-C3 pass in Simora). Open, all
  the user's: C-65 step 7 and A-12, B-12, C-04, C-09 (hardware), C-22 launch text (at publishing)
- **Last updated:** 2026-12-06

## Done since last design sync (v0.4)

- Phase A and B tasks (A-01..A-14 but A-12, B-01..B-11): Core buses, analog, PWM, counters, timers, DMA, AnalogStream,
  CubeMX mode (`tools/ioc.py`), pin solver, chip/caps data, drivers repository, size bench, Arduino layer.
  Details in `docs/plan/phase-a.md`, `phase-b.md`, `phase-b-review.md`.
- Phase C (D-049): Simora (separate repository, 0009) holds emulator, models and runner; Verino the `sim` level.
- C-65 NXP i.MX RT1064 (change note 0010, proposed): `mcuxpresso` backend; 15 examples pass in Simora's Renode
  on `mimxrt1064_evk` with twins (`stream` added 2026-12-03: PIT interrupt per sample, 0021; Simora PIT model).
  i.MX RT `delay_ms` now waits at least the time asked and sleeps (WFI) between ticks, as on STM32 (0008); all 29
  RT scenario pairs (examples and Simora spikes) rerun. Pad/clock tables are from the Teensy 4 core and the SDK, not the manual.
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
- Pin solver for STM32 stand-alone boards (0013): AF table abilities, the timer order of `Pwm::begin()`, EXTI
  lines, F1 remap groups, DAC caps, console pins per board, solder-bridged pairs (`may_be_joined`), shared pins
  with a note (`shared`), ST morpho connectors used after the Arduino header (`morpho`). ESP: modules hand out
  only their pads, labelled boards (XIAO) only their labels.
- Board files (`chipdata/boards/`, each with its source): Nucleo F411RE/F446RE/G071RB/L476RG/L432KC/F767ZI, Blue Pill,
  BlackPill F401CC, ESP32-C3/S3 modules, XIAO ESP32S3 (ST UMs, Zephyr, ST BSPs, Espressif, Seeed).
- Arduino layer (0016, 0017): `setup()`/`loop()` sketches, `analogRead`, overridable `Print`, fixed-size `String`;
  unchanged Adafruit libraries (BME280, SSD1306, MAX31855, RTClib) pass in Simora (`arduino_*` examples).
- PSRAM and web: `examples/psram`, `web_server` (esp_http_server, `lru_purge_enable`), `web_client`
  (esp_http_client + cJSON) on ESP-IDF; `VR_EXT_RAM` and brief `ext_ram: true` (0018); `verino_web.h` HTTP +
  WebSocket over vr::net with a non-blocking `poll()` (0019), `examples/web_dashboard` on ESP32-C3 and BlackPill +
  W5500. Measured in Simora: an idle browser connection, three reloading tabs or a dead WebSocket peer keep the 1 s
  push period (worst gap 1000 ms); workbench in headless Chromium for 60-120 s: no stall, no console error.
  Placement decided: `verino_web.h` stays an opt-in Core header (0019).
- STM32 `delay_ms` sleeps (`WFI`) between ticks, same wait as HAL_Delay (0008 still holds); all 192 Renode
  scenarios and twins rerun.
- Breakout module catalog (`chipdata/modules`), board header/label/on-board data for Simora's workbench.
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
| weather (2.7x smaller than Arduino on F411; ESP32 51 % of Arduino core 3.x) | bench/size, 2026-11-20 | |
| Simora workbench template (BME280 + SSD1306) | F446RE / G071RB / L432KC / F767ZI | 14 448 / 18 232 / 14 836 / 14 960 B |
| W5500 MQTT (workbench example) | F446RE / G071RB / L432KC / F767ZI | 17 888 / 22 336 / 18 828 / 19 268 B |
| Wi-Fi MQTT / BLE UART (workbench) | ESP32-C3 | 293 444 / 300 362 B |
| web_dashboard (verino_web, RAM 4 624 B on F411) | BlackPill F411 + W5500 / ESP32-C3 sim | 23 100 / 351 316 B |

## Change notes awaiting review

- Applied-pending-review: 0008 delay_ms at least, 0009 Simora, 0011 Pin OpenDrain, 0012 app-core idle watchdog,
  0013 STM32 pin solver, 0014 F767 stand-alone, 0015 TCP server, 0016 sketch entry and analogRead, 0018 external
  RAM, 0019 web server with WebSocket, 0020 Core names and diagnostics for code that LLMs write, 0021 AnalogStream
  on i.MX RT by a PIT interrupt per sample.
- 0010 NXP i.MX RT1064 family, 0017 Arduino layer: overridable Print::write and fixed-size String: proposed.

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
