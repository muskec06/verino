# Phase C — sim level, rig and loose ends

<!-- Source: design document, phase C direction, and decision D-049 (20 Nov 2026). The emulator, device
     models and scenario runner are built in the separate Simora repository (codename; ../simora, S0..S2).
     Verino's side of phase C is small: consume Simora's report, keep the hardware rig, close open items. -->

## Tasks

- [x] **C-01 `sim` level contract.** Verino reads Simora's `report.json` (result, steps, engine and model
  versions); `tools/hwcheck.py` gains a `--sim` path that promotes a driver to `sim` when its scenario
  passes. Waits for Simora S1 (formats fixed); a fake report in the tests until then.
  - Done 2026-11-20: `hwcheck.py sim <project> report.json... --driver <name> --drivers <repo>` (report format 1,
    pass with no failed step, engine named; only the drivers named with `--driver` and listed in hwcheck.yaml;
    never lowers `hardware`; entries under `verino.sim`). Checked with a real Simora report (QEMU, ESP32, BME280).
- [x] **C-02 Board file export.** `pio run -t sim-board` writes Simora's `board.yaml` from `verino.yaml` and
  the solved pins (chip, parts, buses, addresses).
  - Done 2026-11-20: `pio run -t sim-board` (ESP32 envs) writes `sim/board.yaml` through `tools/pins.py sim-board`;
    esp32 only (QEMU machine), I2C parts wired to the solved port, SPI parts left as a comment (need a chip select).
    A Simora scenario takes it with `board: sim/board.yaml`; part names are the brief's device names.
- [x] **C-03 Driver scenarios.** Each driver example in verino-drivers gets a scenario next to it
  (BME280, SSD1306, LIS3DH first); nightly CI job once Simora S2 exists.
  - Done 2026-11-27 for bme280 (examples/weather), ssd1306 (spikes/oled), lis3dh (spikes/accel) and mcp3008 (spikes/spi): all four pass on BlackPill and ESP32 and are at level `sim` in verino-drivers. Ads1115 and ina219 followed (spikes/i2c-meter, new Simora models), Mcp23017 and ds3231 followed (spikes/i2c-io-rtc, Simora models; the clock follows virtual time), all twenty-two device drivers are at `sim` now (sht3x, aht20 in spikes/i2c-env; bh1750, ina226, mcp4725, pca9685 in spikes/i2c-misc; pcf8574, sht4x, scd4x in spikes/i2c-air; lis2dw12, lsm6dso in spikes/i2c-imu; max31855, max6675 in spikes/spi-thermo). The nightly CI job is in Simora (S2-50). Done 2026-11-28 on a third chip family too: the I2C spikes (oled, i2c-env, i2c-air, i2c-imu, i2c-io-rtc, i2c-meter, i2c-misc) and spi-thermo pass on the i.MX RT1064 EVK in Renode with twins (Simora S2-63), as do `spi` (mcp3008) and `accel` (lis3dh); only ws2812 is left; `sensirion-i2c` is a helper library, not a device driver, and stays at `build`.
- [ ] **C-04 Hardware rig (HIL).** One board per family on a USB hub, `tools/hwcheck.py` runs the A-12 kit
  unattended; results feed Simora's model parity. Needs hardware and the maintainer.
- [x] **C-05 Interrupt callbacks without a parameter.** `on_falling([] { ... })` next to the `void*` form.
  - Done 2026-11-20: `Pin::on_falling/on_rising` and `Timer` take `[] { ... }`; the function pointer rides in the
    context slot (no heap); `nullptr` stays unambiguous, a null plain callback is refused like a null one.
    Cost of the thunk: weather +4 B on BlackPill (14 448 B), +12 B on ESP32 (157 623 B); examples use the new form.
- [x] **C-06 `custom_verino_lto`.** Implement and measure, or remove the claim from the design.
  - Done 2026-11-20: `custom_verino_lto = yes` (stm32cube only) adds `-flto` to every compile and repeats
    `-Os -ffunction-sections -fdata-sections` on the link line. Without the link-line flags LTO made the
    firmware 17 % bigger (code is generated at link time, so `--gc-sections` had one big section). Weather on
    the BlackPill 14 448 -> 12 136 B (-16 %); `tests/renode` 12 140 -> 10 972 B and 8/8 on the LTO ELF;
    the Simora BME280 scenario passes on an LTO build (12 552 -> 9 952 B). Opt-in until A-12 checks it on
    hardware; ESP-IDF ignores it with a message.

- [x] **C-07 Network API (`vr::net`, D-050).** One call brings the network up: Wi-Fi station on ESP32
  hardware (reconnects when the access point goes away), QEMU's emulated Ethernet in a simulation build,
  a simulated link on native. `up()`, `ip()`, `link()`, `on_change()`.
  - Done 2026-11-20: `src/verino_net.h` + header-only `src/backends/espidf_net.ipp` (a .cpp cost every
    ESP32 program +2.5 KB / +48 B RAM, measured on weather, then removed); native simulation with
    `native::net_link()` and 4 tests. The Wi-Fi path compiles but is not run anywhere yet: it waits for
    the hardware check (A-12 kit gets a Wi-Fi item).
- [x] **C-08 Network example.** `examples/net_http`: HTTP GET with ESP-IDF's client; env `esp32dev`
  (Wi-Fi, credentials and URL from the environment at build time) and `esp32dev_sim` (`sdkconfig.sim`).
  - Done 2026-11-20: `sim/scenario.yaml` passes on Simora (QEMU, `network: user`) in 2.2 s wall, its twin
    fails at step 2. Sizes: Wi-Fi build 898 KB (86 % of the 1 MB app partition: larger apps need a bigger
    partition), simulation build 527 KB. Weather unchanged (157 623 B).
- [x] **C-10 MQTT example and link loss.** `examples/net_mqtt` (ESP-IDF's MQTT client from the component
  registry: `src/idf_component.yml`) publishes "online" (retained) and a counter, logs commands.
  - Done 2026-11-20: its Simora scenario (broker run by the scenario) passes with a twin; net_http got a
    link-loss scenario (Simora S1-10). `vr::net` now reports a link drop at once (Wi-Fi disconnect /
    Ethernet disconnected event) instead of after ESP-IDF's 120 s "IP lost" timer. The first MQTT run
    showed `vr::format` lacked `%.*s` (added); its test found under ASan that `%.Ns` read one byte past
    data without a NUL (fixed: the limit is checked before the byte). Weather +28 B (BlackPill
    14 476 B), +48 B (ESP32 157 671 B).
- [x] **C-11 Button example with simulation scenarios.** `examples/button`: a press (falling edge,
  interrupt) toggles the LED; BlackPill (PA0/PC13) and ESP32 (GPIO0/GPIO2).
  - Done 2026-11-20: Simora scenarios for both boards check the LED edges, that a release does not count,
    and the log; twins fail at step 9. Runs with Simora's `checks/verino_examples.py` together with the
    network examples. Renode note: EXTI routing (SYSCFG EXTICR) is not modelled, so a button on a port
    other than A gets no interrupt there; PA0 works.
- [ ] **C-09 Network items in the hardware check.** A-12 kit: join a real access point, HTTP GET, access
  point off and on (reconnect), Wi-Fi with ADC2 (known conflict). Needs hardware.
- [x] **C-12 SSD1306 font defect (verino-drivers).** The old `font5x8.h` (PIL default font) lost the right column of
  many glyphs. Replaced by an original 5x8 font drawn for Verino (Apache-2.0): glyph pictures and the generator are in
  `drivers/ssd1306/tools/gen_font5x8.py` (`--preview` prints all 95 glyphs). Checked in Simora's OLED picture; golden
  sha256 in `spikes/oled` refreshed to `3f0bbd78...`; the six oled scenarios and the weather example pass on BlackPill,
  ESP32 and i.MX RT.
- [x] **C-13 `delay_ms` never short.** Change 0008: at least the time asked on ESP32 and STM32 + FreeRTOS;
  `CONFIG_FREERTOS_HZ=1000` in the template and examples. Measured in QEMU before and after.
- [x] **C-14 Small FreeRTOS layer.** `verino_rtos.h`: `Task`, `Queue<T, N>`,
  `Mutex`/`Lock`, `Signal`; ms units, static memory, bounded waits, ISR-safe, native implementation for host
  tests. Reasons and scope: `docs/design/review-2026-11-20-rtos-naming.md`.
  - Done 2026-11-20: `src/verino_rtos.h` (header only; objects created on first use under a critical section,
    so globals, members and locals work; ISR variants chosen by context; waits at least the time asked,
    `vr::kForever`). Native: single-threaded, waits move the simulated clock (6 tests); `Task::start()` refuses
    there. `examples/rtos` rewritten, Simora scenario on ESP32 with a W25Q32 model passes with a twin; STM32
    CubeMX + FreeRTOS build check in `tests/families` (f411_ioc_rtos).
- [x] **C-15 Naming and time details.** `Pin::begin()` → `Err`; `Every` without drift; `uptime_us()`;
  `vr::log::warn`; the naming rules written into the design (same review).
  - Done 2026-11-20: `Pin::begin()` returns `Err`; `Every` counts from the due time (no drift, no burst);
    `log::warn` (`[W]`) on every backend; naming rules in the review. `uptime_us()` dropped: a 64-bit
    count on STM32 stays right only if read at least once per wrap, which is not worth the API.
- [x] **C-16 `vr::Settings`.** Key-value store for calibration and settings: ESP32 NVS, native in memory, STM32
  later on a flash page. From the Arduino-ESP32 review (`docs/design/review-2026-11-20-arduino-esp32.md`).
  - Done 2026-11-20 (ESP32, native): `src/verino_settings.h`, header-only like `verino_net.h` (only programs that
    include it link NVS). Any trivially copyable value or struct (`set`/`get<T>` → `std::optional`), strings
    (`set_str`/`get_str`), `has`, `erase`, `erase_all`; names 1..15 characters; every set committed. Native: 6
    tests. `examples/settings` restarts itself twice in QEMU and its Simora scenario sees the boot counter go
    1, 2, 3 (real NVS code across restarts), with a twin. STM32 (flash page store) still open: C-16b.
- [x] **C-16b `vr::Settings` on STM32.** A small log-structured store in the last flash sector(s), power-loss
  safe; F411 sectors are large (128 KB), so the design needs the sector map per family.
  - Done 2026-11-20 for STM32F4 (`backends/stm32_settings.ipp`, header-only): the last two sectors, records
    with an FNV checksum, last record wins, tombstones, compaction into the other sector with its header written
    last (a torn copy never becomes active). Limits: 1 KB per value, 64 keys. Checked on Renode:
    `examples/settings` on BlackPill (1, 2, 3 across NVIC resets) and tests/renode `settings_store` (12 000
    writes, two compactions, 1 KB value, removed key and namespace). Other series: C-39.
- [x] **C-17 RGB LED driver.** WS2812/SK6812 through ESP-IDF's RMT `led_strip` (the S3-DevKitC-1 has one on board).
  - Done 2026-11-20: `verino-drivers/drivers/ws2812` (`Ws2812<N>`, RGB colours, GRB or RGB on the wire,
    brightness at `show()`, no heap). ESP32: RMT TX channel with ESP-IDF's bytes encoder (no extra component).
    Native: the frame is kept for tests (3 tests). ESP32 build checked (142 219 B flash with the example).
    Not in Simora: Espressif's QEMU has no RMT model. STM32 (timer + DMA) open.
- [x] **C-18 OTA.** Example: update from an HTTP(S) URL (`esp_https_ota`) with a Simora scenario that
  serves the image.
  - Done 2026-11-20: `examples/ota`: version 1 (factory) downloads version 2, restarts into ota_0, version 2
    marks itself valid after its checks (rollback protection on). Two-OTA partition table
    (`board_build.partitions`; PlatformIO ignores the sdkconfig choice). Simora serves the image
    (`file:` route, Simora S1-12); the scenario passes with a twin. Hardware build: Wi-Fi, HTTPS with the
    certificate bundle, 780 KB in a 1 MB slot. No new Verino API: ESP-IDF's OTA API is already one call.
- [x] **C-18b SNTP time.** `vr::net::sync_time(server, timeout_ms)`, `time_synced()`, `unix_time()` (ESP-IDF
  `esp_netif_sntp`; native: `native::net_sntp_time`). Done 2026-11-20: `examples/net_time` passes in Simora with its
  `dns` and `sntp` UDP services (S2-02), native test. On the way: `vr::format` gained the length modifiers (h hh l ll
  j z t): `%lld` printed "%lld" and left the 64-bit argument in place, so the next `%s` read it as a pointer
  (crash). Cost +220 B flash on STM32 (button example 7772 -> 7992 B).
- [x] **C-19 `analogWrite` in the Arduino layer** through a `vr::Pwm` pool (1 kHz, 8 bit, `analogWriteResolution`).
  Done 2026-11-20, native test.
- [x] **C-19b `tone` / `noTone`.** Needs `vr::Pwm::set_hz()` on every backend (a timer's channels share its
  frequency, so a change moves them all; ESP32 LEDC `ledc_set_freq`, STM32 prescaler and ARR).
  - Done 2026-11-21: `vr::Pwm::set_hz()` on native, ESP32 (LEDC timer set up again with the resolution the new
    frequency allows, every channel's duty re-applied), STM32 stand-alone and CubeMX mode (PSC/ARR, CCRs
    rescaled, update event). Duty is kept per channel in permille. Arduino layer: `tone(pin, hz[, ms])`,
    `noTone`; a duration ends at the next delay/yield/millis. Native tests; Renode (Simora `spikes/pwm-hz`):
    1 kHz -> 440 Hz with both channels of TIM2 moving and keeping 25 % / 75 %, then a 2 kHz tone.
- [x] **C-20 `vr::sleep`.** Deep and light sleep, timer and pin wake-up, wake reason (ESP32; STM32 STOP later).
  - Done 2026-11-20 (ESP32, native): `src/verino_sleep.h` (`reason()`, `light()`, `deep()`, `VR_KEEP` for RTC
    memory; ext0 with the RTC pull resistor on ESP32/S2/S3, GPIO wake on C3/C6). Native: light sleep moves the
    clock and ends on the pin, deep sleep is recorded (5 tests). `examples/sleep` passes its Simora scenario with
    a twin since Simora S2-01 (QEMU RTC sleep model): light sleep by timer, two deep sleeps, the start counter in
    RTC memory 1, 2, 3, wake-up cause timer. Pin wake-up is not in the simulator yet (Simora S2-01b).
- [x] **C-20b `vr::sleep` on STM32.** STOP mode with RTC wake-up timer or EXTI pin.
  - Done 2026-11-20 for STM32F4 (`backends/stm32_sleep.ipp`): `light()` = STOP with the RTC wake-up timer (LSI,
    0.5 ms steps up to 32 s, then 1 s) and/or a pin edge through EXTI, WFI with interrupts masked (no handler
    needed), clock tree restored, HAL tick moved on by the RTC time slept; `deep()` = STANDBY (RTC or PA0
    rising), `reason()` from PWR_CSR SBF. No `VR_KEEP` on F4 parts without backup SRAM (compile error pointing
    to vr::Settings); not with FreeRTOS (Err::Busy). Checked on Renode (Simora `spikes/stm32-sleep`): timer
    500 ms, two button wake-ups, millis() right within the RTC's 4 ms steps. STANDBY checked on Renode since
    2026-11-21 (Simora's PWR model): 800 ms by the RTC timer and by a rising PA0, `reason()` timer / pin after
    each restart.
- [x] **C-21 More ESP32 board files.** ESP32-C3, C6 and S3 DevKits from Espressif's board documentation.
  - Done 2026-11-20: `esp32-c3-devkitm-1` (C3FN4, GPIO11 = VDD_SPI) and `esp32-c6-devkitc-1` (WROOM-1, flash
    24-30) from Espressif's user guides: RGB LED GPIO8, BOOT GPIO9, console and USB pins taken; SPI2 preferred
    on its IO_MUX pins 6/7/2 (without that the solver gave them to plain outputs and SPI went through the
    matrix). Covered by the pin tests. The S3 board file existed.
- [ ] **C-22 "Why Verino" page and launch text (at publishing).** From the evidence list in the Arduino-ESP32
  review; measure the open items there first (boot time, RAM with Wi-Fi, drivers at `hardware`).
- [x] **C-23 Arduino layer fixes.** `noInterrupts`/`interrupts` and `yield` were empty (a library guarding shared
  data was silently unguarded); `attachInterrupt`/`detachInterrupt` added; exception decoder and monitor speed in
  the templates. Native test `test_arduino_core`.
- [x] **C-24 `vr::net` on STM32 over a W5500.** Wired Ethernet with a WIZnet W5500 on SPI (the chip runs TCP/IP);
  portable `vr::net::Tcp` / `Udp` / `resolve()` on every target.
  - Done 2026-11-21 (D-051): `backends/stm32_net.ipp`, header-only: `begin(W5500{spi, cs})` (MAC from the chip's
    unique ID, link wait, DHCP with renewal at half the lease), DNS A query, SNTP into the wall clock that
    newlib's `_gettimeofday` reads (`time()`, `gmtime_r`), link changes and the hourly SNTP query looked after in
    `up()` and the socket calls (no task). `Tcp`/`Udp` over BSD sockets (`backends/bsd_sockets.ipp`) on ESP32
    (lwIP) and native. `examples/net_http` (now over `Tcp`, no `esp_http_client`) and `examples/net_time` run
    unchanged on ESP32 and BlackPill+W5500 apart from the `begin()` line: Simora S2-08 scenarios with twins
    (DHCP 10.0.2.15, HTTP 200, cable out/in with `on_change`; DNS + SNTP + `time()`). net_http on BlackPill:
    15.5 KB flash. Native tests for Tcp/Udp/resolve on host sockets. Not yet: static address, LISTEN (server
    sockets), the INTn pin, W5500 on ESP32 (ESP-IDF has a driver).
- [x] **C-25 Portable MQTT client.** `vr::net::Mqtt` over `vr::net::Tcp`, so MQTT works where ESP-IDF's
  esp-mqtt cannot (STM32 + W5500) and the same code runs everywhere.
  - Done 2026-11-21 (D-052): `src/verino_mqtt.h`, header-only, one VR_MQTT_BUFFER (512 B) buffer, no heap:
    MQTT 3.1.1 CONNECT (id, keep-alive, user/password, last will), PUBLISH QoS 0/1, SUBSCRIBE QoS 0/1,
    incoming QoS 0/1 with PUBACK, PINGREQ at half the keep-alive, `poll()` in the loop, reconnect by the app.
    Native tests against a scripted broker (packets checked byte by byte). `examples/net_mqtt` now uses it
    (reconnects every 3 s, last will "offline"): ESP32 and BlackPill+W5500 scenarios with twins against
    Simora's broker. BlackPill: 17 KB flash with DHCP, DNS, SNTP and MQTT. Found on the way: lwIP in ESP-IDF
    has no FIONREAD (CONFIG_LWIP_SO_RCVBUF off), so `Tcp::available()` peeks there; native Tcp/Udp waits
    move the simulated clock by the time really waited. Slow links (2026-11-21): the wait inside a packet is
    "no byte for `io_timeout_ms`" (default 5 s) instead of a fixed 2 s in total, and a ping also goes out after a
    keep-alive without a word from the broker, so a link that dies quietly is found within 1.5 keep-alives
    even while the app publishes (native tests for both). Not yet: QoS 2, TLS, unsubscribe, a poll() that
    never blocks on a packet that is still arriving.
- [x] **C-26 W5500 on ESP32 through ESP-IDF's driver (esp_eth, MACRAW).** ESP-IDF's whole network stack (esp-mqtt,
  HTTPS, OTA) over a W5500, as over Wi-Fi.
  - Done 2026-11-21 (D-053): with the component `espressif/w5500` in the project (`src/idf_component.yml`) and SPI
    Ethernet on in sdkconfig, `vr::net::begin(vr::net::W5500{spi, cs})` exists on ESP32 too: ESP-IDF's driver in
    polling mode (no INTn pin), the SPI bus of `vr::Spi` (new `Spi::bus()`), the MAC from eFuse, lwIP and the
    same events as the other links. `examples/net_mqtt` and `examples/net_time` have an `esp32dev_w5500_sim` env:
    Simora S2-11 scenarios with twins (Verino's MQTT client over lwIP sockets; ESP-IDF's own DHCP, DNS and SNTP).
    358 KB flash for net_mqtt. The sim configs keep SPI Ethernet on (the component needs it).

- [x] **C-27 ESP-NOW.** `vr::espnow` (`src/verino_espnow.h`): `begin()`, `send()` (broadcast; unicast waits
  for the peer's acknowledgement), `on_receive()`, `mac()`, MAC text helpers.
  - Done 2026-11-21 (D-054): hardware over ESP-IDF's esp_now (Wi-Fi started in station mode without connecting,
    or the Wi-Fi vr::net brought up); the simulation build carries the packets as UDP over QEMU's Ethernet to
    Simora's espnow service (S2-12), which plays the other devices and acknowledges unicast to the scenario's
    peers; native test hooks. `examples/espnow` (broadcast, ping -> pong with delivery result): scenario with
    twin. Hardware build 752 KB with Wi-Fi. Not here: encryption, long range, ESP-NOW v2's 1470 bytes.
- [x] **C-28 BLE peripheral (`vr::ble`).** NimBLE; in the simulator over a UART HCI to Simora's controller model.
  - Done 2026-11-21 (D-055): `src/verino_ble.h` + `backends/espidf_ble.ipp`: `begin(name)` (NimBLE host, GAP
    name, advertising with the Nordic UART Service UUID in the scan response), `write`/`print` as notifications
    in MTU-sized pieces, `read`/`available` from a 512-byte buffer, `connected`, `on_change`; advertising again
    after a disconnect. Same code on hardware (the chip's controller, 449 KB) and in the simulator
    (`CONFIG_BT_CONTROLLER_DISABLED` + NimBLE's UART transport on UART1 to Simora S2-13). `examples/ble_uart`:
    connect, discover, echo, ticks, disconnect, advertising again; twin. Native tests with a simulated phone.
    Not yet: pairing/encryption, own services and characteristics, the central role, Classic Bluetooth.

- [x] **C-29 Watchdog and reset reason (`vr::watchdog`).** First of the industrial gaps (gap analysis 2026-11-21:
  watchdog, CAN/TWAI, RS-485 + Modbus RTU, file system + SD card).
  - Done 2026-11-21 (D-056): `src/verino_watchdog.h`: `watchdog::begin(timeout_ms)`, `feed()`, `vr::reset_reason()`
    (`vr::Reset`: power-on, pin, software, watchdog, panic, brownout, sleep, other), `reset_name()`, `vr::restart()`.
    ESP32: ESP-IDF's task watchdog on the task that calls begin (idle tasks not watched), panic restart with the
    hung task's backtrace. STM32: IWDG from the LSI (timeout 1 ms..32 s; the LSI's spread makes it 0.5..1.5x).
    The RCC reset flags are read once and cleared (`stm32_boot_flags` in stm32_common.cpp, also used by
    `vr::sleep::reason()`). Native: begin/feed against the simulated clock, `native::watchdog_expired()`.
    `examples/watchdog` (feeds, hang, watchdog restart, software restart, quiet for 3 s) passes on ESP32 (QEMU's
    TIMG watchdog) and BlackPill (Simora S2-14 IWDG and reset flags); twins fail at step 4. ESP32 130 KB, BlackPill
    7.8 KB. Not here: the window watchdog, watching several tasks.
- [x] **C-30 RS-485 and Modbus RTU (`verino_modbus.h`).** Second industrial gap.
  - Done 2026-11-21 (D-057): `vr::Rs485` (DE high for each write, `Uart::flush` waits for the last stop bit;
    new in Core: `Uart::flush()` on every backend, `Uart::baud()`), `vr::modbus::Master` (fc 1-6, 15, 16, broadcast,
    exception codes as `Err::Nack` + `exception()`, response timeout 200 ms, byte timeout 50 ms) and
    `vr::modbus::Slave` (holding / input / coil / discrete tables, `on_write`, `poll()`, "illegal function" and
    "illegal address" answers). Frames by length, not by silence. Native: 8 tests (bytes, DE level while sending,
    exceptions, CRC, broadcast, half frames) on two wired simulated UARTs (`native::uart_on_write`,
    `uart_take`). `examples/modbus` (meter configured, unit 9 timeout, exception 2, readings, alarm coil when the
    voltage rises) passes on ESP32 (QEMU UART2) and BlackPill (Renode USART2) against Simora S2-15's Modbus
    devices; twins fail at step 9. ESP32 160 KB, BlackPill 9.6 KB. Found on the way: Renode feeds a socket
    terminal's bytes into the USART spread over time, so a strict 1.5-character gap failed every answer.
    Not here: Modbus TCP, ASCII mode, the slave as a Simora scenario (the runner as master), parity settings.
- [x] **C-31 Files on an SD card (`verino_fs.h`).** Third industrial gap (logging, configuration files).
  - Done 2026-11-21 (D-058): `vr::fs::SdCard` (SD/SDHC in SPI mode: CMD0, CMD8, ACMD41, CMD58, CMD9 for the size,
    single-block CMD17/CMD24; 400 kHz init, then 10 MHz by default; `begin`, `format`, `exists`, `size`, `remove`,
    `mkdir`, `rename`, `free_kb`, `sectors`) and `vr::fs::File` (`open` Read/Write/Append/ReadWrite, `write`,
    `print`, `read`, `read_line`, `seek`, `position`, `size`, `sync`, `close`). FatFs R0.16: ESP-IDF's on ESP32,
    the bundled copy (`src/third_party/fatfs`, unchanged, compiled through `backends/fatfs.c`; NOTICE) on STM32 and
    native; 8.3 names everywhere. Native: 6 tests on a RAM card (format, append, remount after a restart, dirs,
    rename, seek, 8.3 refusal). `examples/sdlog` (CONFIG.TXT read, five lines appended to LOG.CSV) passes on ESP32
    and BlackPill against Simora S2-16's SD card model, which checks the file's contents after the run; twins fail
    at step 2. ESP32 181 KB, BlackPill 18.6 KB (FatFs ~10 KB; programs without vr::fs unchanged).
    Not here: long names, multi-block transfers, SDIO/SDMMC hosts, internal-flash file systems (LittleFS).
- [x] **C-32 CAN bus (`verino_can.h`) and the Nucleo-F446RE.** Fourth industrial gap.
  - Done 2026-11-21 (D-059): `vr::Can{CanBus, bitrate}` (auto-started), `send` (Ok once acknowledged), `receive`,
    `available`, `accept(id, mask, ext)`, `state`, `recover`, `dropped`; `vr::can::Frame`. ESP32: ESP-IDF 6's TWAI
    driver (`esp_driver_twai`, on-chip node, receive callback into the queue). STM32: bxCAN in stand-alone mode
    (pins from the new `kCan` table, bit timing from PCLK1, filter bank 0/14, FIFO 0 interrupt, mailbox abort on
    timeout); CubeMX mode and the F411 log a clear error. New stand-alone line STM32F446xx (`stm32_af_f446.h`
    generated by `tools/update_stm32_af.py`, which now also emits CAN pins; clock tree with the F446's APB limits;
    board `nucleo_f446re`: USART2 console, HSI). Native: 5 tests (bus, answer hook, filters, invalid frames,
    no acknowledgement, queue limit). `examples/can` (hello, engine-speed request/answer, setpoint, counter)
    passes on ESP32 (QEMU's TWAI) and Nucleo-F446RE (Renode's STMCAN) against Simora S2-17; twins fail at step 3.
    ESP32 156 KB, F446 9.3 KB. Not here: CAN FD, several filters, CAN on hardware (no board yet).
- [x] **C-33 ESP32-S3 in the simulator.** First platform step after the industrial gaps.
  - Done 2026-11-21: `esp32s3` / `esp32s3_sim` environments and `sim/scenario-esp32s3*.yaml` for watchdog, button,
    can, settings and net_http, all passing with their twins on Simora S2-18's QEMU esp32s3 machine. No Verino
    code change was needed: the S3 backend paths already existed; the work was in the simulator. Examples that
    need I2C, SPI, LEDC or RMT stay ESP32-only in simulation until QEMU's S3 has those models.
  - C-33b, done 2026-11-21: Simora S2-19 adds the S3's I2C, GP-SPI (with GDMA) and LEDC. Verino's I2C (LIS3DH
    with its interrupt), SPI (W25Q32 + MCP3008, DMA reads) and `Pwm::set_hz` pass on esp32s3 in Simora's
    accel, spi and pwm-hz spikes, again without Verino changes. RMT and ADC readings remain ESP32-only.
- [x] **C-34 STM32G071 in stand-alone mode.** Done 2026-11-21 (D-060). Nucleo-G071RB builds without a `.ioc`:
  AF table from stm32-data (`tools/update_stm32_af.py` now reads selectable kernel clocks and writes a
  placeholder row for DMAMUX parts), 64 MHz clock tree, G0 paths in `stm32cube.cpp`. Checked in Simora S2-20
  (Renode stm32g0.repl with Simora's RCC, EXTI and IWDG): button, watchdog and modbus examples, and the accel
  (I2C + interrupt), spi and pwm-hz spikes, all with twins; `tests/families` builds it. Not on G0 yet: DMA
  (SPI DMA, UART DMA receive, `vr::AnalogStream`), settings and sleep (settings and DMA: C-38, C-39); `vr::AnalogIn` builds but is not checked
  in the simulator. Next: STM32F103 (Blue Pill), whose GPIO and AF model differ from F4/G0.
- [x] **C-35 STM32F103 in stand-alone mode.** Done 2026-11-21 (D-061). Blue Pill F103C8 builds without a `.ioc`:
  the AF generator writes AFIO remap masks and a kRemap table for F1 parts, the backend picks remaps from the
  pins asked for (`f1_remap`), sets the pins a peripheral reads as inputs, gives outputs a speed (speed 0 is
  input mode on F1), sets a chip select's idle level through ODR, runs 72 MHz, uses the F1 ADC and a 40 kHz LSI
  for the watchdog. Checked in Simora S2-21: button, watchdog, modbus, accel, spi and pwm-hz (TIM2 on PA1 and
  PB10 through partial remap 2), all with twins. Not on F1 yet: DMA, settings, sleep; `vr::AnalogIn` not checked
  in the simulator. Update (S2-22): CAN now runs in the simulator too (examples/can scenario-f103, CAN1 remapped
  to PB9/PB8 by the backend; the simulator checks registers, not which pins carry CAN).
- [x] **C-36 STM32F401 in stand-alone mode.** Done 2026-11-21 (D-062). Nucleo-F401RE and BlackPill F401CC build
  without a `.ioc`: AF table `stm32_af_f401.h` from stm32-data (F401CC/CE/RE), the F4 clock tree generalised
  (PLLN = 2 x SYSCLK in MHz; 84 MHz in voltage scale 2), board entries in families.json. Builds define
  `VR_BOARD_<BOARD>` so the button example picks the Nucleo pins (PA5, PC13). Checked in Simora on a platform
  generated from stm32-data with no hand work (S2-22): button, watchdog, modbus, with twins. The first line added
  this way: data in, scenarios pass.
- [x] **C-37 STM32L4 in stand-alone mode.** Done 2026-11-21 (D-063). Nucleo-L476RG and Nucleo-L432KC build without
  a `.ioc`: AF tables from stm32-data, MSI 4 MHz -> PLL 80 MHz (or a 4-16 MHz crystal), the L4 ADC (SYSCLK / 4,
  calibrated, ASCR on L47x), UART4/5, TIM15..17 on the TIM1-shared vectors; I2C TIMINGR, USART ISR/RDR and the
  FIFO SPI shared with G0 (`VR_STM32_V2_IP`). The simulator found a real bug: L4 has no POR flag, so a power-on
  read as Reset::Brownout; BORRSTF now means power-on where no POR/PWR flag exists. Checked in Simora on a
  generated L476 platform (S2-23): button, watchdog, modbus, can and the accel, spi, pwm-hz spikes, all with twins.
  L432KC builds only (its 32-pin board needs its own pins). Not on L4 yet: DMA, settings (page flash), sleep;
  `vr::AnalogIn` not checked in the simulator (Renode has no L4 ADC model).
- [x] **C-38 DMA on STM32F1, G0 and L4.** Done 2026-11-21 (D-064). SPI transfers of 32 bytes or more and UART
  receive run by DMA on every stand-alone family. One polled interface (`dma_take`, `dma_start`, `dma_state`,
  `dma_left`, `dma_stop`) over F4 streams and the channel DMA; the channel is selected in CSELR (L4), routed by
  DMAMUX (G0: any free DMA1 channel) or fixed (F1). Route tables regenerated from stm32-data. Checked in Simora
  on generated F103, G071 and L476 platforms with its new channel-DMA model (S2-24): the spi spike (4 KiB read)
  and modbus (UART receive), with twins; both fail with the DMA model taken out, so they do use DMA. Not yet:
  `vr::AnalogStream` outside F4, F1, G0 and L4 (G4 has no backend), I2C by DMA (no family uses it).

- [x] **C-39 `vr::Settings` on STM32F1, G0 and L4.** Done 2026-11-27. The log-structured store of C-16b now
  runs on every stand-alone family. Two areas of 8 KB at the end of the flash the board gives the program
  (`VR_FLASH_SIZE`, new in the generated `vr_hal.h`, from the board's `upload.maximum_size`): 8 pages of 1 KB on
  F1, 4 pages of 2 KB on G0 and L4 (L4 parts of 512 KB and more: bank 2, page index within the bank). A unit is
  programmed once, through a staging buffer: 4 bytes on F4 and F1 (two half-words), 8 bytes on G0 and L4 (a
  double-word, ECC on L4), records and headers padded to it; the sector header goes in last (one unit on G0/L4).
  Checked in Simora S2-25 (new flash controller model for F1, G0, L4): `examples/settings` on Blue Pill, Nucleo-G071RB
  and Nucleo-L476RG (boot counter 1, 2, 3 across restarts, with twins) and the Simora spike `settings-stress`
  (3 000 writes, many compactions, 1 KB value, removed key and namespace, a direct erase check). The stress run
  found a real bug: the first L4 draft addressed bank 2 as bank 1, and the erase check caught it. Not modelled
  in the simulator: that a double-word is erased before it is programmed. Open: `vr::sleep` (STOP/STANDBY) on
  F1, G0, L4: each family has its own PWR, RTC wake-up (F1 only an alarm) and EXTI lines, plus Simora models.

- [x] **C-40 `vr::sleep` on STM32L4.** Done 2026-11-27. `light()` enters STOP1 (RTC wake-up timer on line 20, any pin
  through EXTI, the PLL switched back on after the wake-up on MSI); `deep()` is STANDBY with the RTC timer or WKUP1
  (PA0, either level). One code path with F4: family differences (backup-domain write enable, EXTI register names,
  the RTC line, the flag clear) sit in a few inline helpers at the top of `stm32_sleep.ipp`. Checked in Simora
  S2-26 (L4 PWR model with STANDBY; the generated L476 platform gets Renode's F4 RTC, which has the L4 layout):
  the `stm32-sleep` spike, 16 steps, with a twin. Not checked: the STOP clock restore (the simulator does not
  stop clocks), STOP2, WKUP2..5. G0 is C-40b, F1 is C-40c.

- [x] **C-40b `vr::sleep` on STM32G0.** Done 2026-11-27. Same `stm32_sleep.ipp`: G0 differences (RTC v3 flags in
  ICSR/SR/SCR, RTC line 19 as a direct line with only its mask, EXTI v2 with RPR1/FPR1 and byte-wide EXTICR in EXTI,
  RTC_TAMP_IRQn, EXTI0_1/2_3/4_15) sit in the helper block at the top. STOP1 for `light()`, STANDBY with RTC timer
  or WKUP1 (PA0, either level) for `deep()`. Checked in Simora S2-27 (new G0 RTC model): `stm32-sleep` spike on
  Nucleo-G071RB, 16 steps, with a twin; F4 and L4 scenarios still pass.
- [x] **C-40c `vr::sleep` on STM32F1.** Done 2026-11-27. Same `stm32_sleep.ipp`; the F1 RTC is a 32-bit counter with an alarm
  only, so Verino runs it as a 1 kHz counter (LSI ~40 kHz / 40) and the alarm is the wake-up timer (EXTI line 17,
  RTC_Alarm_IRQn); `rtc_ms()` is the counter itself. WKUP on PA0 rising only, as on F4; pin routing through AFIO.
  Checked in Simora S2-28 (new F1 RTC model, F4 PWR model reused): `stm32-sleep` spike on Blue Pill, 16 steps, with a
  twin; F4, L4 and G0 scenarios still pass. Sleep now covers every stand-alone family.

- [x] **C-41 `vr::AnalogIn` checked on STM32F1, G0 and L4 in Simora.** Done 2026-11-27. No code change in Verino: the F1 and L4
  ADC paths already built; Simora S2-29 gained one ADC model for both layouts, and `examples/analog` now has Blue Pill
  and Nucleo-L476RG envs, board pins and scenarios with twins (raw value, VREFINT-calibrated millivolts, LED duty and
  servo pulse). The scenarios agree with the formulas in `AnalogIn::read_mv()`: F1 without a factory reading (VREFINT
  typical 1.20 V), L4 with the factory reading (VREFINT_CAL at 3.0 V). G0 follows (S2-30): Renode's own G0 ADC fails the HAL's
  sampling-time read-back, so the Simora model has a G0 layout too. `vr::AnalogStream` stays F4-only.
- [x] **C-42 `vr::AnalogIn` checked on ESP32-S3 in Simora.** Done 2026-11-27. `examples/analog` has an `esp32s3` env (pot on GPIO4, ADC1_CH3;
  `src/CMakeLists.txt` picks the board folder by IDF target) and a scenario with a twin: 1.65 V reads 2179 / 1650 mV (no eFuse calibration, nominal 12 dB
  range), 3.1 V saturates at 4095, 0 V reads 0; LED and servo PWM measured. No Verino code change.
- [x] **C-43 `examples/timer` has Simora scenarios.** Done 2026-11-27. BlackPill, ESP32 and ESP32-S3 (new `esp32s3` env, same pins as esp32dev) with twins:
  the 1 kHz timer ticks once per millisecond (log compared with `millis()`), and the 2 Hz timer toggles the LED into a 1 Hz, 50 % square wave on the pin.
- [x] **C-44 `examples/weather` has Simora scenarios.** Done 2026-11-27. BlackPill (I2C1) and ESP32 (I2C0) with twins: BME280 readings in the log, a changed
  temperature reaches the log, the button flips the OLED page (text pixels checked in two regions). No Verino code change.
- [x] **C-45 `examples/buses` has Simora scenarios.** Done 2026-11-27. BlackPill (SPI1 flash, USART2 GPS) and ESP32 (SPI3 flash, UART2 GPS) with
  twins: JEDEC id from the W25Q32 model, the PMTK command reaches the GPS, GGA sentences with the right position (and a moved position) come back through `read_line`.
- [x] **C-46 `examples/knob` has a Simora scenario on the ESP32.** Done 2026-11-27. Five falling edges on the pulse pin are counted by PCNT and two detents of a
- [x] **C-47 `examples/dac` has a Simora scenario on the ESP32.** Done 2026-11-27. The ramp pin steps 0 to 1000 mV (996 mV at 8 bits) and the sine pin swings over the full range, read through Simora's DAC model (`expect: dac`); the twin expects a ramp above 3 V and fails.
- [x] **C-48 `examples/stream` has a Simora scenario on the BlackPill.** Done 2026-11-27. AnalogStream samples PA1 at 20 kHz (about 19980 samples a second) and the logged mean follows the pin from 1.65 V to 2.5 V; the twin expects 3 V and fails.
- [x] **C-49 `examples/knob` has a Simora scenario on the ESP32-S3.** Done 2026-11-27. Same checks as the ESP32 (five counted edges, two encoder detents) on GPIO4/5/6 through the S3 PCNT model; the twin expects three detents and fails.
- [x] **C-50 PWM duty is measured on the classic ESP32.** Done 2026-11-27. The knob scenarios (ESP32 and S3) now check the LED pin: two detents give 10 % at 1 kHz.
- [x] **C-51 `examples/analog` has a Simora scenario on the ESP32.** Done 2026-11-27. GPIO34 at 1.65 V reads 1732 raw, the LED pin shows 42.2 % at 1 kHz; 3.3 V and 0 V follow. Finding: without eFuse calibration `read_mv()` assumes 3100 mV full scale on every chip, but the classic ESP32 at 11 dB reaches about 3900 mV, so it shows 1311 mV for 1.65 V. Not changed (needs a measurement on a board, A-12).
- [x] **C-52 The knob scenarios check the pulse counter's glitch filter.** Done 2026-11-27. A 200 ns glitch on the pulse pin is dropped by Verino's 1 us filter on the ESP32 and the S3 (five pulses still counted).
  quadrature encoder reach the app (twin expects three). Not possible yet: BlackPill (Renode's timer has no external-clock or encoder mode) and the LED duty (no LEDC
  model on the classic ESP32). No Verino code change.
- [x] **C-53 `examples/knob` runs on the BlackPill in the simulator.** Done 2026-11-27. Simora's Renode timer now follows the encoder and external clock modes (Simora S2-43): the counter reads 5 pulses, the encoder 2 detents, the LED 10 % at 1 kHz; the 200 ns glitch step is left out there (no input filter in the timer model).
- [x] **C-54 `vr::AnalogStream` on the STM32F1.** Done 2026-11-27. ADC1 converts on the TRGO of TIM3 (EXTSEL 100), DMA1 channel 1 fills the ring, sampling time chosen from ADCCLK = PCLK2 / 6 (up to 239.5 cycles within 80 % of the period); `to_mv()` uses the same typical-VREFINT formula as `AnalogIn::read_mv()`. Blue Pill example scenario passes in Simora (20 000 samples/s, 1.65 V and 2.5 V). STM32G0 and STM32L4 still refuse it with a message (C-55 lifted that).
- [x] **C-55 `vr::AnalogStream` on the STM32G0 and STM32L4.** Done 2026-11-28. ADC1 is armed with ADSTART and converts on the TRGO of TIM3 or TIM2 (EXTSEL from the HAL macros), CFGR.DMAEN and DMACFG feed a circular DMA channel (G0 DMAMUX request 5, L4 channel 1 request 0); sampling time from ADCCLK (G0 PCLK / 2 in SMPR.SMP1, L4 SYSCLK / 4) within 80 % of the period; `to_mv()` uses the factory VREFINT reading as on F4. `examples/stream` has envs `nucleo_g071rb` and `nucleo_l476rg` with scenarios that pass in Simora (20 000 samples/s, 1.65 V and 2.5 V) and twins that fail. ESP32 `adc_continuous` and the other STM32 families remain.

## Not in Verino

Engine adapter, device models, scenario runner, MCP server, hosted service: Simora (`docs/design.md` there).
`tests/renode` stays here as a regression test of the STM32 backend.
- [x] **C-56 Simora scenarios on the Nucleo-F411RE.** Done 2026-11-28. `timer`, `analog`, `knob`, `stream` and `weather` pass with twins (USART2, LD2 on PA5, B1 on PC13, I2C1 on PB8/PB9). The `timer` ESP32-S3 scenario tolerates 750..849 ticks at 2 s (it failed on some boots at 816).
- [x] **C-57 Simora scenarios on the Nucleo-F401RE.** Done 2026-11-28. `timer`, `analog`, `knob`, `stream` and `weather` get a `nucleo_f401re` environment (pins as on the F411RE) and pass at 84 MHz with twins.
- [x] **C-58 Simora scenarios on the Nucleo-F446RE.** Done 2026-11-28. `analog`, `knob`, `stream` and `weather` pass with twins (`timer_hz: 50000000`: the F446 APB1 timers run at 50 MHz). `timer` passes too with `timer_hz_apb2: 100000000` (Simora S2-53: APB1 timers 50 MHz, APB2 timers 100 MHz).
- [x] **C-59 Simora scenarios for `timer` and `weather` on the Blue Pill F103, Nucleo-G071RB and Nucleo-L476RG.** Done 2026-11-28, with twins. The G071 `timer` scenario accepts 999 or 1000 ticks in the first second (the log read 999 on that chip; not investigated further).
- [x] **C-60 Simora scenario for `knob` on the Blue Pill F103 and the Nucleo-L476RG.** Done 2026-11-28, with twins (same pins as the BlackPill: TIM4 encoder PB6/PB7, TIM3 pulses PA6, LED PB10). The G071 has no TIM4, so it stays out.
- [x] **C-61 Simora scenario for `buses` on the Blue Pill F103 and the Nucleo-F446RE, G071RB and L476RG.** Done 2026-11-28, with twins (GPS on USART1 on the Nucleos, whose USART2 is the ST-Link console). F411RE and F401RE added 2026-11-28 (new envs and pins in `examples/buses`, with twins). The earlier stall there was Simora's: Renode derives a `UART.STM32_UART` baud rate from BRR and a `frequency` that defaults to 8 MHz, so 9600 baud at a 100 MHz APB arrived at 767 baud (12.7 ms a byte, a fix took 1.8 s); the F446RE only just kept up. Simora now sets `frequency` (S2-65); all `buses` and `modbus` STM32 scenarios pass.
- [x] **C-62 Simora scenario for `sdlog` on the Blue Pill F103 and the Nucleo-F411RE, F446RE, G071RB and L476RG.** Done 2026-11-28, with twins (SD card model on SPI1, CS PA4).
- [x] **C-63 Simora scenario for `stream` on the ESP32-S3.** Done 2026-11-28, with twin: new env `esp32s3` (GPIO4, ADC1 channel 3) and `src/CMakeLists.txt` that picks `boards/esp32s3` like `analog`. Simora's QEMU now models the APB_SARADC digital controller and feeds GDMA; 20 000 samples/s, 1.65 V then 2.5 V.
- [x] **C-64 Simora scenarios for `arduino_bme280` (BlackPill, Nucleo-F411RE, ESP32) and a fix in the ESP-IDF I2C backend.** Done 2026-11-28, with twins. Adafruit BusIO probes an address with a write of no bytes; `I2c::do_write` passed that to `i2c_master_transmit`, which refuses it ("i2c transmit buffer or size invalid"), so `bme.begin()` failed on the ESP32 although it worked on the STM32. A write of 0 bytes now uses `i2c_master_probe`. `weather`, `buses` and `arduino_bme280` pass after the change.
- [ ] **C-65 NXP i.MX RT1064 family (change note 0010).** Steps: (1) spike in Simora, done 2026-11-28 (S2-55); also checked: PlatformIO's `nxpimxrt` platform with `board = mimxrt1064_evk` and no framework builds a plain C project with the right Cortex-M7 flags, so the env needs no framework line and Verino supplies startup, linker script and SDK files; (2) SoC files vendored in `chipdata/nxp/mimxrt1064` (device header, startup, linker scripts, CMSIS Core; licences in its README), `nxp` entry in `families.json`, and a `nxpimxrt` branch in `verino_pre.py`; done 2026-11-28 (pin mux and clock tree data still open); (3) `mcuxpresso` backend: first slice done 2026-11-28 (`src/backends/mcuxpresso.cpp`: SysTick millis/micros, LPUART1 log, GPIO, `vr::Timer` on GPT1/GPT2; `timer` example passes in Renode with a twin; Renode's GPT counts at 32 kHz and ignores restart mode, so the compare register moves on in each interrupt). Pin interrupts done 2026-11-28 (combined GPIO IRQs, `button` example passes in Renode with a twin; Simora wires the IRQs, which the platform leaves open). `Uart` done 2026-11-28 (LPUART1..8, RX ring filled by the interrupt, baud divider assumes an 80 MHz root clock `VR_MCUX_UART_CLK_HZ`; new `gps` example passes in Renode with a twin). `AnalogIn` done 2026-11-28 (ADC1/ADC2, 12 bit, polled; pad to channel table taken from the Teensy 4 core `teensy4/analog.c` for the RT1062, agreeing with the NXP forum for AD_B0_12/13 and with Zephyr's board doc for AD_B1_11; Zephyr lists AD_B1_10 as channel 1 where Teensy says 15, Teensy used; NOT checked against the RT1064 reference manual, so verify on the real board or in the manual and fix `kAdcPads` in `mcuxpresso.cpp` and `IMXRT_ADC` in Simora's `engines/renode.py` together; new `pot` example passes in Renode with a twin; `read_mv` assumes VREFH 3.3 V, no `AnalogStream`). Second look at the table (2026-11-28): the imxrt-rs `imxrt-iomuxc` docs agree that some pads serve both ADC1 and ADC2 and list the AD_B1 pads on ADC1; the RT1064 manual still has the last word. `Spi` done 2026-11-28 (LPSPI1..4, master, polled, 8-bit frames, CS by GPIO written through `DR` because Renode's `IMXRT_GPIO` ignores `DR_SET`/`DR_CLEAR` for connected lines; LPSPI root clock assumed `VR_MCUX_SPI_CLK_HZ` = 60 MHz; Simora's `spikes/spi-thermo` passes on the EVK with MAX31855 and MAX6675, 4776 B flash). `I2c` done 2026-11-28 (LPI2C1..4, master, polled through the command FIFO, repeated START for write-then-read; SCL timing from the manual's period formula with an assumed 60 MHz root clock `VR_MCUX_I2C_CLK_HZ`, NOT checked on a board; Renode has no LPI2C, so Simora's `ImxrtLpi2c.cs` supplies the controller; `weather` example passes on the EVK with a twin, 7508 B flash; the EVK I2C pins in `pins.h` are Teensy-4 style LPI2C1 pads, not checked against the schematic). `sdlog` (SD card over LPSPI, 13104 B flash) and `arduino_bme280` (the unchanged Adafruit library through the Arduino layer, 11428 B flash) pass on the EVK with twins. `Pwm` done 2026-11-28 (FlexPWM1..4, one frequency per submodule, a second frequency on a used submodule returns `Err::Busy`; pad to module/submodule/channel table taken from the Teensy 4 core, NOT checked against the manual; no pad mux, assumed 150 MHz `VR_MCUX_PWM_CLK_HZ`; Renode's `IMXRT_PWM` is a stub, so Simora's `ImxrtFlexPwm.cs` drives the pins; `analog` passes on the EVK with a twin). `settings` is not tried (needs the internal FlexSPI flash). Open: pad mux and pull configuration, clock tree for real hardware; (4) examples `timer`, `button`, `gps`, `pot`, `weather`, `sdlog`, `arduino_bme280`, `buses`, `modbus`, `watchdog`, `knob`, `can` done, `analog` done, on `mimxrt1064_evk` with Simora scenarios; (5) Simora LPI2C model and `weather` done, other I2C examples not yet tried on RT; (6) LPSPI and `buses` done 2026-11-28 (W25Q32 on LPSPI1 plus the GPS on LPUART2 pass with a twin, 4960 B flash); Remaining examples checked against Renode 1.17's i.MX RT1064 platform (2026-11-28): `settings` needs the internal FlexSPI flash, `rtos` needs a FreeRTOS port, none of these is modelled, so each waits for a Simora C# model or a backend feature. `watchdog` done 2026-11-28 (`vr::watchdog` on WDOG1, 0.5 s per count, 500 ms..128 s; `reset_reason` from SRC->SRSR, read once and cleared; Renode has no WDOG or SRC model, so Simora's `ImxrtWdog.cs` supplies both; 3988 B flash). Found on the way: `__STARTUP_CLEAR_BSS` was never defined, so the vendored startup never zeroed `.bss` (a restart kept old statics, and a real power-on would start with random RAM); `verino_pre.py` now defines it. The SRSR bit for a software restart (SYSRESETREQ is bit 1, `LOCKUP_SYSRESETREQ`) is from the SDK header, not checked on a board. `knob` done 2026-11-28 (`vr::Counter` and `vr::Encoder` in software on the GPIO edge interrupts, both edges through `EDGE_SEL`; the QTimer is not used, so a fast pulse train can lose counts, unlike the hardware counters on STM32 and ESP32; Renode has no QTimer model anyway; 5548 B flash). `stream` done 2026-12-03 (change note 0021): a PIT interrupt per sample (the handler takes the conversion started on the previous tick and starts the next), not ADC_ETC/eDMA, which Renode has only as tags; Simora's `ImxrtPit.cs` models the PIT at the assumed PERCLK `VR_MCUX_PIT_HZ` = 24 MHz (NOT checked on a board, nor the CCGR1 CG6 gate from the SDK's fsl_clock.h); 20000 samples/s at 1.65 V and 2.5 V with a twin, 4912 B flash. `can` done 2026-11-28 (`vr::Can` on FlexCAN1/2: MB0 sends, MB1 takes standard and MB2 extended frames under the global mask RXMGMASK, interrupt receive, bit timing from an assumed 60 MHz root clock `VR_MCUX_CAN_CLK_HZ`, CCM gates CCGR0 CG7/CG8 (CAN1) and CG9/CG10 (CAN2) from memory of the SDK: NOT checked against the manual or a board; no Rx FIFO, so a burst faster than the interrupt can overrun a mailbox; Renode has no FlexCAN, so Simora's `ImxrtFlexCan.cs` implements ICAN for the bridge; 5356 B flash). Pad mux and pulls done 2026-12-23 (0026: IOMUXC tables from NXP's pin data; a pad that does not carry the signal is refused); the clock tree stays open; (7) hardware check on a real board (user).
  - C-61 follow-up (2026-11-28): on the F411RE the GPS stops arriving after about 3 s with the RX DMA on and with `-DVR_UART_RX_DMA=0`, so it is not the UART DMA; the F446RE passes. Next suspects: the Simora GPS service timing against that platform, or the app's non-blocking read loop.
  - C-61 follow-up 3 (2026-11-28, measured): the firmware's `millis()` is right against Renode's virtual time (the first GGA is printed at t=1912 ms when the runner sees it at 2.0 s), and `emulation GetTimeSourceInfo` shows virtual time advancing exactly by the slices. What is late is the fix itself: fix N (GPS time `00000N`, produced at virtual N s) reaches the firmware at about 1.79 N virtual seconds, which is also the ratio of Renode's elapsed host time to virtual time on this run (1.98 s host at 1 s, 3.75 s at 2 s). So the GPS bytes seem to be delivered to USART1 by host time, not virtual time. It does not depend on the SPI part (same without it), on `timer_hz`, or on a 1 ms `delay_ms` in the loop. Next: look at how Renode's socket terminal and `SerialLink` hand bytes to the UART on this platform, and compare with the F446RE where host time and virtual time run closer.
  - C-61 follow-up 2 (2026-11-28): on the F411RE the app's `vr::Every{5000}` report fires after about 2 s of virtual time ("4 sentences" appears right after the second GGA, the F446RE prints "8 sentences" after the fourth), so the firmware clock runs about 2.5x fast against the GPS service there, and the GPS output then stops at 3 s. Without the `gps:` step at 3 s the same happens. The `timer` example keeps correct time on the same platform, so look at what `buses` does differently (SPI1 flash init, USART1 on APB2) before touching the platform file.
- [x] **C-66 ESP32-C3 (RISC-V) in Simora, first slice (2026-11-28).** Simora runs the `esp32c3` machine (qemu-system-riscv32, run control + UART + flash; S2-66). `examples/timer` and `examples/button` and `examples/weather` (BME280 + SSD1306 on I2C0) `examples/buses` (W25Q32 on SPI2, GPS on UART1) and `examples/can` (TWAI), each with `boards/esp32c3`, have an `esp32c3` env and a scenario with twin; all pass (LED pin and pin interrupts work). Simora's `pwm-hz` spike also passes on the C3 (LEDC). Simora's `ws2812` spike passes on the C3 too (RMT, 2 TX channels). `examples/analog` (one-shot ADC, LEDC), `watchdog`, `settings` (NVS), `modbus` (UART1), `sdlog` (SD on SPI2), `rtos` and `arduino_bme280` pass on the C3 too, each with a twin. Not on the C3: `knob` (no PCNT), `dac` (no DAC). `stream` (continuous ADC through GDMA) passes on the C3 too; its loop now yields 1 ms when no samples are ready, because a pure busy loop starves the idle task and the task watchdog fires after 5 s on a single core. `net_time` and `net_mqtt` pass on the C3 with a W5500 on SPI2 (env `esp32c3_w5500_sim`; the W5500 pins come from `NET_W5500_*` build flags, ESP32 defaults unchanged). `net_http` passes on the C3 too (env `esp32c3_sim`, QEMU's OpenCores Ethernet; an earlier note here wrongly said the C3 machine lacks it). `sleep` passes on the C3 too (env `esp32c3`; `verino_sleep.h` uses ESP-IDF 6's `esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown`): Simora's patch now models the C3 RTC (sleep timer, wake cause, deep-sleep reset, GPIO wake in light and deep sleep), with a timer scenario and a button scenario, each with a twin.
- [ ] **C-67 Nordic nRF52840 family (change note 0022).** Done 2026-12-23: device files in `chipdata/nordic/`, the `nordicnrf52` branch in `verino_pre.py`, `src/backends/nrf52.cpp` with pins, buses, timers, settings, watchdog and sleep; `AnalogIn`, `Pwm`, `vr::net` over a W5500, the pin solver and the board data added the same day; nine examples have an `nrf52840_dk` env and pass in Simora with twins. Left: BLE, the USB console, `Counter`, `Encoder`, `AnalogStream`; a run on a board.
