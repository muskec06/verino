# Status

<!-- Rewritten by the coding session at the end of every session (/handoff). Keep under ~80 lines. -->

- **Design version:** 0.4
- **Phase:** C — sim level (via Simora), rig, loose ends
- **Current task:** phase C code work is done (C-65 i.MX RT1064 and C-66 ESP32-C3 pass in Simora). Open, all
  the user's: C-65 step 7 and A-12, B-12, C-04, C-09 (hardware), C-22 launch text (at publishing)
- **Last updated:** 2026-11-30

## Done since last design sync (v0.4)

- Phase A and B tasks (A-01..A-14 but A-12, B-01..B-11): Core buses, analog, PWM, counters, timers, DMA, AnalogStream,
  CubeMX mode (`tools/ioc.py`), pin solver, chip/caps data, drivers repository, size bench, Arduino layer.
  Details in `docs/plan/phase-a.md`, `phase-b.md`, `phase-b-review.md`.
- Phase C planned (D-049): Simora (separate repository, formerly Tezgah, change note 0009) holds the emulator,
  device models and scenario runner; Verino keeps the `sim` level, the rig kit and `tests/renode`.
- C-65 NXP i.MX RT1064 (change note 0010, proposed): `mcuxpresso` backend; 14 examples pass in Simora's Renode
  on `mimxrt1064_evk` with twins. Pad/clock tables are from the Teensy 4 core and the SDK, not the manual.
- C-66 ESP32-C3: every example that the chip can run passes in Simora's QEMU (riscv32) with twins, including
  BLE (NimBLE over UART HCI), ESP-NOW, MQTT, SNTP, link loss, OTA (after a QEMU cache fix in Simora) and sleep.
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
- Board files (`chipdata/boards/`, each with its source): Nucleo-F411RE, F446RE, G071RB, L476RG (Arduino +
  morpho), L432KC (UM1956), F767ZI (Arduino part of Zio, D11/JP6 note), Blue Pill F103C8, BlackPill F401CC;
  ESP32-C3-MINI-1, C3-WROOM-02, S3-WROOM-1 N8R8/N8/N8R2, Seeed XIAO ESP32S3; S3 DevKitC-1 header.
  Sources: ST UM1724/UM1956/UM1974, Zephyr board files, ST BSPs, Espressif and Seeed documents.
- Breakout module catalog (`chipdata/modules`), board header/label/on-board data for Simora's workbench.
- verino-drivers: 29 drivers at `sim` level in Simora (plus the sensirion-i2c support library) (DS18B20 timing to 500/65/5 us; dht, hcsr04, ds18b20,
  lcd1602, mpu6050, tft, vl53l0x added).

## Measurements (flash, `pio run`)

| Program | Board | Flash |
|---|---|---|
| weather | BlackPill F411 / ESP32 (IDF 6.1) / i.MX RT1064 EVK | 14 444 / 157 611 / 7 508 B |
| weather (2.7x smaller than Arduino on F411; ESP32 51 % of Arduino core 3.x) | bench/size, 2026-11-20 | |
| Simora workbench template (BME280 + SSD1306) | F446RE / G071RB / L432KC / F767ZI | 14 448 / 18 232 / 14 836 / 14 960 B |
| W5500 MQTT (workbench example) | F446RE / G071RB / L432KC / F767ZI | 17 888 / 22 336 / 18 828 / 19 268 B |
| Wi-Fi MQTT / BLE UART (workbench) | ESP32-C3 | 293 444 / 300 362 B |

## Change notes awaiting review

- 0008 delay_ms at least, 0009 simulator renamed Simora, 0011 Pin OpenDrain, 0012 app-core idle watchdog,
  0013 STM32 pin solver, 0014 STM32F767 stand-alone, 0015 TCP server, 0016 Arduino sketch entry and
  analogRead: applied-pending-review.
- 0010 NXP i.MX RT1064 family, 0017 Arduino layer: overridable Print::write and fixed-size String: proposed.

## Open questions for the design session

- Board files: is a Zephyr devicetree an acceptable source when ST's manual has the table only as a figure
  (G071RB morpho) or is not readable here (F446RE/G071RB Arduino, F767ZI Zio)? Used so far, named in each file.
- Should the `morpho`, `shared` and `may_be_joined` board keys go into the design's board-data section?
- D-012 and the Arduino layer: exempt `src/arduino/` from the `virtual` rule (0017)?

## Risks / blockers

- Nothing has run on a board yet (A-12, B-12, C-04, C-09): every backend is compiled, host-tested and simulated.
- i.MX RT1064 pad, channel and clock tables are not checked against the reference manual.
- Nucleo-L432KC SB16/SB18 default state not read (the solver keeps each pair as one signal); F767ZI D11 shares
  PA7 with the Ethernet PHY while JP6 is fitted (examples/net_mqtt on F767 hard-codes PA7 MOSI).
- verino-drivers is local only; Verino CI and verino-drivers CI check out each other: publish both together
  (needs the user's yes). GitHub Actions blocked by billing (user).
- `espins-cli check` runs only in CI (installing it is refused here).
- design_check: ok=60, fail=1: D-012 on `src/arduino/Print.h` (virtual `Print::write`, needed by Adafruit GFX;
  change note 0017 asks the design session to exempt the opt-in Arduino layer).
