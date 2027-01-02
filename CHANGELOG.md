# Changelog

All notable changes are documented here. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## Unreleased

- `verino_power.h`: `vr::power::warn(mv, on_fall)` and `vr::power::fell()` tell when the supply falls, in time to switch a load off and save a value: the STM32's voltage detector, the nRF52840's
  power-fail comparator, the M031's brown-out detector, and the ESP32, S3 and C3's detector, which warns first and resets at its lowest level. `examples/power` (docs/changes/0042).
- I2C on the ESP32 family waits for a part that stretches the clock: 13 ms on the ESP32 (the unit's limit), 25 ms on the others. ESP-IDF's own 2 ms ended such a read with an error, which the other backends bear.
- `verino.yaml`: a driver is named once. `pio run -t drivers` copies the drivers of `devices:` too; `drivers:` stays for a driver without a device (docs/changes/0041).
- `pio run -t pins` and `-t sim-board` work on every platform, not only on the ESP32 family. The build solves an outdated `include/pins.h` there too, when `verino.yaml` names the
  environment's board; a hand-written `pins.h` is left alone.
- `gpio: onboard` in `verino.yaml` takes the board's own LED or button on every board. On STM32 boards the button's pin was refused even by its name (`PC13`). NUCLEO-F401RE has a board file.
- `examples/button`, `sleep` and `settings` are one source for every chip, without `#if`; `design_check.py` (row APP-1) holds the examples to it (docs/changes/0040).
- An application may write `using namespace vr;` (`tests/short_names`); not together with the Arduino layer.
- `verino.yaml`: `devices: [{name: flash, driver: w25q}]` is enough for the pin solver, on every chip family: it adds the bus and the driver's pins (`FLASH_CS`), refuses a driver
  that does not run on the board, and ends `pins.h` with the app's objects as comments to copy (docs/changes/0039). A pin written under `pins:` stays.
- `tools/drivers.py needs`: a driver's `library.json` names the parts of Verino that it uses (`uses`, read from the source) and the pins that it takes (`pins`); `check` holds both
  against the source, `info` shows them (docs/changes/0038).
- Microchip SAM D21, Arduino Zero (docs/changes/0044): `Pin` with interrupts, `Uart`, `I2c`, `Spi`, `vr::net` on a W5500, `AnalogIn`, `AnalogStream`, `AnalogOut`, `Pwm`, `Counter`, `Encoder`, `Timer`, `Settings`,
  `power`, watchdog, sleep, FreeRTOS. `platform = atmelsam`, `board = zero`, no framework. `tools/pins.py` solves a brief for the board. Checked in Simora, not on a board.
- Nuvoton NuMicro M031/M032 (docs/changes/0037): `Pin` with interrupts, `Uart`, `I2c`, `Spi`, `AnalogIn`, `AnalogStream`, `Pwm`, `Counter`, `Encoder`, `Timer`, `vr::net` on a W5500, `Settings`, watchdog, sleep, FreeRTOS, delays and logging on the NuMaker-M032SE, with a PlatformIO platform
  of our own in `tools/platformio/numicro`. `tools/pins.py` solves a brief for the board; every driver of `verino-drivers` but `ws2812` runs on it. Checked in Simora, not on a board.
- i.MX RT: the log console sets its rate, 115200 baud. It was left at the reset's 1.25 Mbaud: a terminal would have shown nothing readable. Found by Simora's LPUART model; no board has run it yet.
- i.MX RT: `vr::micros()` and `vr::millis()` stay right while interrupts are off for more than 1 ms (`vr::NoIrq`), as on STM32; a DHT sensor is read there now. The first call
  no longer counts 1 ms too many, which sent `micros()` back at the first tick (an HC-SR04 read in `begin()` was "missing").
- Template, examples and `tools/ioc.py` name the version of every PlatformIO platform (docs/changes/0036); projects that exist keep their line.
- `vr::millis64()` and `vr::micros64()`: the time since the start without the turn after 49.7 days or 71.6 minutes, on every chip (docs/changes/0035).
- `vr::Partition` (`verino_partition.h`, ESP32 family and native): raw bytes in a data partition, for loggers and tables (docs/changes/0035); `examples/partition`.
- ESP32 family: only programs that use `vr::AnalogIn` or `vr::AnalogStream` contain ESP-IDF's ADC driver. It was in every program, and with it a calibration that runs
  before `main()` on all chips but the ESP32 and S2 and waits for the ADC without a limit: on an emulator without an ADC no program started (docs/changes/0034).
- ESP32 family: with a running `vr::AnalogStream` the application's task could stay at priority 20 after the network came up, and tasks of lower priority starved;
  the stream's lock belongs to ESP-IDF's timer task now.
- `vr::net::begin(Wifi)` on the simulator's Ethernet leaves GPIO5 alone; it took it as the PHY's reset, and I2C on that pin stopped (ESP32-C3).
- ESP32 family: `vr::AnalogStream` keeps `VR_ANALOG_STREAM_SAMPLES` samples between two reads, as documented; it lost samples after 256 whatever the setting.
- `vr::Settings` on STM32, nRF52840 and i.MX RT erases a sector once in each round, not twice: the flash lasts twice as long, and the pause when an area is full is half as long.
- `vr::net::begin(Wifi)` may be called again, with another name or password; it returned `Err::Busy` (a product that is set up by phone needs it after a typing error).
- `vr::I2c::limit(max_hz)`, also on `I2cDevice`: a driver tells the bus in `begin()` how fast its part may be clocked; the bus gets slower, never faster
  (docs/changes/0033). `I2c::hz()` gives the speed.
- ESP32-C5: pin data and the board ESP32-C5-DevKitC-1 for the pin solver, from the data sheet and ESP-IDF's headers. No library code had to change.
- ESP32 family: PlatformIO's platform `espressif32@9.0.0` (ESP-IDF 6.1.1, GCC 15, Arduino-ESP32 4.0) in the template and the examples, for every chip
  (docs/changes/0032). Do not mix it with 8.0.0 in one project: delete `.pio` and `sdkconfig.<env>` when you move.
- The CAN example runs on the ESP32-C5 and C6 too, the sleep example on the C6.
- Wi-Fi: the log says once why the access point is not joined (no such name, refused: is the password right?, security does not match).
- The network, web, OTA and BLE examples run on the simulated ESP32-C6 over the chip's own Wi-Fi and BLE driver; MQTT and BLE on the ESP32, S3, C3 and C5 too
  (envs `<chip>_wifi`, `<chip>_radio`: the product build, no simulation flags).
- ESP32 family: any number of I2C parts on one bus (the ninth address got `Err::Invalid`) and any number of SPI clock and mode settings (the fifth, on the
  ESP32 the fourth, got `Err::Invalid`).
- `vr::net::unix_time()` and `time()` on STM32, nRF52840 and i.MX RT no longer fall back by 49.7 days when that time has passed since the last
  synchronisation; a DHCP lease of more than 40 days is renewed after 20 (W5500 on STM32).
- `vr::I2c` on stand-alone STM32, nRF52840 and i.MX RT frees a bus on which a part holds SDA low (nine clocks and a STOP) and repeats the transfer (docs/changes/0031).
- `vr::net` with a W5500: the network comes back by itself after a missing cable at power-up, loose wires or a lost supply of the chip, on the ESP32 family
  and STM32; `begin()` may be called again after `Err::Invalid`; the network examples no longer stop when the network is missing at power-up (docs/changes/0030).
- ESP32-C3: `vr::Counter` and `vr::Encoder` count by GPIO interrupts, as on the i.MX RT (docs/changes/0029).
- `verino_rtos.h` on stand-alone STM32, nRF52840 and i.MX RT: tasks, queues, mutexes and signals with a FreeRTOS copy that joins the build when a file of the
  project includes the header (docs/changes/0028). i.MX RT: GPIO and timer interrupts at priority 5 instead of 0.
- STM32H743 stand-alone (Nucleo-H743ZI, 400 MHz): GPIO, UART, I2C, SPI, ADC with streaming, PWM, timers, counters, CAN (FDCAN, classic frames), settings,
  sleep and watchdog (docs/changes/0027).
- `vr::sleep` on the STM32F7; its over-drive, which 216 MHz needs, comes back after a light sleep before the PLL is chosen.
- `vr::Can` on the STM32G4 (FDCAN1 to FDCAN3, classic frames), with the CAN example on the Nucleo-G474RE.
- `verino_rtos.h` on the i.MX RT and nRF52840 says that there is no FreeRTOS, in place of a linker error.
- nRF52840: `vr::Counter` (GPIOTE, PPI, TIMER), `vr::Encoder` (QDEC) and `vr::AnalogStream` (SAADC with EasyDMA, 1 Hz to 200 kHz); the pin solver
  has the roles there and on the i.MX RT.
- `vr::sleep` on the STM32G4 and C0 (C0: alarm A wakes it, below 24 h); `vr::Settings` on the STM32F7 (the last two sectors of 256 KB) and the i.MX RT1064 (2 x 8 KB at the end of its flash).
- i.MX RT1064 with `custom_verino_link = flash`: functions in `CodeQuickAccess` are copied to the ITCM at start.
- `vr::sleep` compiles for the STM32F446 (its wake-up pin bit has another name); sleep example: scenarios for the ESP32-S3.
- Pin solver, STM32: roles `counter`, `encoder_a` and `encoder_b` (a whole timer, A on channel 1 and B on channel 2, PWM on other timers).
- Pin solver, ESP32: an analog input goes to ADC1 before ADC2, which `vr::AnalogStream` and Wi-Fi cannot use.
- `vr::sleep` on the i.MX RT says that it is missing, in place of a linker error.
- Fix: `vr::Settings` did not compile on the STM32L432 (one flash bank).
- Fix: `vr::micros()` on the i.MX RT1064 went back by 1 ms when a tick fell into a `vr::NoIrq`, so a `delay_us()` there could end at once (1-Wire slots broke at times). A pending tick is counted now.
- Fix: `vr::AnalogIn` and `vr::AnalogStream` on the STM32G0 and C0 read inputs IN15 and above (G071: PB11, PB12, PC4, PC5; C071: PB0 to PB2). The ADC's sequencer had a mode with 4 bits a rank, so PB12 read PA0.
- `examples/analog` runs on the Nucleo-F767ZI in Simora (the F7 has the ADC of the F4), with a scenario and its twin.
- Core: `vr::High`/`vr::Low`, `I2cDevice::write_read`, and a compile-time message for `!err` on `vr::Err` (change note 0020).

- `verino_web.h` (change note 0019): a header-only web server with WebSocket over vr::net (routes, fixed buffers, RFC 6455 with its own SHA-1), so one web app runs on ESP32 and STM32 + W5500. `examples/web_dashboard`: a live page (pot pushed when it moves, LED commands back over the same WebSocket) on the ESP32, the ESP32-C3 simulator and a BlackPill with a W5500. `poll()` never waits: requests are read as their bytes arrive, idle and half-sent ones time out (`VR_WEB_TIMEOUT_MS`), silent WebSocket clients are pinged and dropped (`VR_WEB_PING_MS`), so an idle browser connection or a phone that went away does not stop the live page. When every request buffer is taken, a connection that has sent nothing for `VR_WEB_IDLE_MS` (500 ms) gives way, so two browsers opening the page at once wait half a second instead of two.
- STM32: `vr::delay_ms` sleeps (`WFI`) between SysTick interrupts instead of spinning like `HAL_Delay`; the same wait, less power, and Renode skips the idle time (the BlackPill + W5500 dashboard in the workbench went from 0.73x to 0.89x real time on a 2-core machine, Renode CPU 100 % to 60 %).
- `verino_web.h`: gzip-compressed pages. A project's `web/` folder is compressed into `include/web_assets.h` at every build (`tools/web_assets.py`, run by `verino_pre.py`) and served with `WebServer::asset()` (`Content-Encoding: gzip`; 406 to a client without gzip). `examples/web_dashboard` keeps its page in `web/index.html`: 2837 bytes in 1480 of flash (BlackPill flash 25068 -> 24176 B, RAM +96 B).
- W5500 backend: a connection that arrives between LISTEN and the status read is accepted instead of being lost.
- `examples/web_server`: `lru_purge_enable`, so keep-alive browsers with several tabs cannot fill esp_http_server's sockets; the page polls one request at a time with a 3 s limit.
- External RAM the Verino way (change note 0018): board data `psram`, brief `ext_ram: true` gives `pins::EXT_RAM_BYTES` and an sdkconfig check, `VR_EXT_RAM` / `vr::in_ext_ram()` in Core; `examples/ext_ram` runs one app on an ESP32-S3 with PSRAM (1 MB ring) and an ESP32-C3 without (16 KB). `pins.py sim-board` writes the S3/C3 machine and the PSRAM.
- `examples/web_client`: a REST client with ESP-IDF's `esp_http_client` and cJSON: settings from `GET /api/config`, readings posted as JSON to `/api/readings`, defaults when the server has no settings; runs in Simora on the ESP32, S3 and C3 against the HTTP stub.
- `examples/web_server`: web server mode with ESP-IDF's `esp_http_server`: a dashboard page and a JSON API (`GET /api/status`, `POST /api/led` with cJSON), several connections at once; runs in Simora on the ESP32, S3 and C3.
- `examples/psram`: a 1 MB ring and a 256 KB static table in the module's PSRAM with ESP-IDF's own API (`heap_caps_malloc(MALLOC_CAP_SPIRAM)`, `EXT_RAM_BSS_ATTR`) on ESP32-WROVER, ESP32-S3-WROOM-1 N8R2 (quad) and N8R8 (octal); Verino's core stays heap-free. Runs in Simora with QEMU's PSRAM model (`psram_mb`, `psram_octal`).
- `vr::Settings` (flash store) on STM32F1, STM32G0 and STM32L4, as on F4: two 8 KB areas at the end of the flash the board's linker script gives the program; the generated `vr_hal.h` has `VR_FLASH_SIZE`. Examples/settings runs on Blue Pill, Nucleo-G071RB and Nucleo-L476RG in Simora.
- `vr::sleep` on STM32L4, STM32G0 and STM32F1 (STOP and STANDBY, RTC timer or pin wake-up; on F1 the RTC alarm is the timer, 1 ms steps), checked in Simora.
- `examples/analog` runs on the ESP32 in the simulator (Simora's SAR ADC model); knob and pwm-hz measure PWM on the ESP32 through the new LEDC model.
- `examples/knob` runs on the ESP32-S3 too (env `esp32s3`, Simora's S3 PCNT model).
- `examples/stream` runs in the simulator on the BlackPill (timer-triggered ADC with circular DMA through Simora's F4 models).
- `vr::AnalogStream` on the STM32F1 (ADC1 triggered by TIM3, DMA1 channel 1); `examples/stream` runs on the Blue Pill in the simulator.
- `vr::AnalogStream` on the STM32G0 and STM32L4 (ADC1 triggered by TIM3 or TIM2, circular channel DMA); `examples/stream` runs on the Nucleo-G071RB and Nucleo-L476RG in the simulator.
- `examples/knob` runs on the BlackPill in the simulator (Simora's Renode timer with encoder and external clock modes).
- `examples/dac` runs in the simulator on the ESP32 (ramp and sine pins read back through Simora's DAC model).
- `examples/knob` runs in the simulator on the ESP32 (pulse counting and a quadrature encoder through Simora's PCNT model).
- `examples/buses` runs in the simulator on BlackPill and ESP32 (flash id, Simora's GPS service on a UART).
- `examples/weather` runs in the simulator on BlackPill and ESP32 (BME280 and SSD1306 models, button page flip).
- `examples/timer` runs in the simulator on BlackPill, ESP32 and ESP32-S3 (tick count against millis, LED square wave measured on the pin).
- `examples/analog` also runs on ESP32-S3 in Simora (SENS ADC model, scenario with twin).
- `examples/analog` runs on Blue Pill, Nucleo-G071RB and Nucleo-L476RG in Simora (ADC models for F1, G0 and L4), with scenarios and twins.
- SPI (transfers of 32 bytes or more) and UART receive use DMA on STM32F1, STM32G0 and STM32L4 too, as on STM32F4:
  no gaps between SPI bytes at high clocks, no interrupt per received byte. `vr::AnalogStream` stays STM32F4-only.
- New stand-alone family STM32L4: STM32L476xx (Nucleo-L476RG) and STM32L432xx (Nucleo-L432KC) at 80 MHz, with the L4
  ADC, UART4/5 and TIM15..17; no settings or sleep there yet. Seven examples and spikes run on the L476 in Simora.
- Fix: on STM32L4 (no POR flag) `vr::reset_reason()` called a power-on a brownout; it is now `Reset::PowerOn`.
- New stand-alone lines STM32F401xC/xE (Nucleo-F401RE, BlackPill F401CC, 84 MHz): the F411 backend code, settings and sleep included. The button,
  watchdog and modbus examples run on it in Simora, on a platform made from stm32-data.
- STM32 builds define `VR_BOARD_<BOARD>` (e.g. `VR_BOARD_NUCLEO_F401RE`) so one app can pick a board's pins.
- The can example runs on the Blue Pill (CAN1 on PB9/PB8) in Simora.
- New stand-alone line STM32F103xB (Blue Pill F103C8, 72 MHz): pins, I2C, SPI, UART with receive, PWM and `set_hz`, timers, EXTI, watchdog and ADC without a CubeMX project; AFIO pin remaps are chosen from the pins you pass. No DMA on F1 yet; settings and sleep stay STM32F4-only. The button, watchdog and modbus examples run on it in Simora.
- New stand-alone line STM32G071xx (Nucleo-G071RB, 64 MHz): pins, I2C, SPI, UART with receive, PWM and `set_hz`, timers, EXTI, watchdog and ADC without a CubeMX project. No DMA on G0 yet (`vr::AnalogStream` returns `Err::Invalid`); settings and sleep stay STM32F4-only. The button, watchdog and modbus examples run on it in Simora.
- ESP32-S3 simulation: watchdog, button, can, settings and net_http examples have `esp32s3` environments and Simora scenarios.
- `verino_can.h`: `vr::Can` (classic CAN, filter, receive queue) on ESP32 (TWAI) and STM32 bxCAN; new stand-alone board Nucleo-F446RE (STM32F446xx). `examples/can` runs in Simora on both.
- `verino_fs.h`: files on an SD card in SPI mode, `vr::fs::SdCard` and `vr::fs::File` over FatFs (8.3 names) on ESP32, STM32 and native. `examples/sdlog` runs in Simora on both families.
- `verino_modbus.h`: `vr::Rs485` (DE pin around each write) and Modbus RTU `vr::modbus::Master` / `Slave` (function codes 1-6, 15, 16), header-only on every target. `vr::Uart::flush()` and `baud()`. `examples/modbus` runs in Simora on both families.
- `verino_watchdog.h`: `vr::watchdog::begin(timeout_ms)` / `feed()` (ESP-IDF task watchdog on ESP32, IWDG on STM32), `vr::reset_reason()` with `vr::reset_name()`, and `vr::restart()`. `examples/watchdog` runs in Simora on both families.
- `verino_ble.h`: `vr::ble`, a BLE peripheral with a serial line (Nordic UART Service) in one call: `begin(name)`, `print`/`write`, `read`/`available`, `connected`, `on_change`. In the simulator the same NimBLE code runs against Simora's BLE controller, which plays the phone. `examples/ble_uart`.
- `verino_espnow.h`: `vr::espnow` (broadcast and acknowledged unicast, receive handler, MAC helpers) on ESP32; in the simulator the same code runs against Simora, which plays the other devices. `examples/espnow`.
- W5500 on ESP32: with ESP-IDF's `espressif/w5500` component in the project, `vr::net::begin(vr::net::W5500{spi, cs})` brings Ethernet up through ESP-IDF's driver, so esp-mqtt, `esp_http_client`, SNTP and OTA work over it as over Wi-Fi. `examples/net_mqtt` and `examples/net_time` show it (env `esp32dev_w5500_sim`). `vr::Spi::bus()` gives a bus's port and pins.
- `verino_mqtt.h`: `vr::net::Mqtt`, an MQTT 3.1.1 client (QoS 0/1, last will, keep-alive) over `vr::net::Tcp` that runs on ESP32, STM32 + W5500 and native. `examples/net_mqtt` uses it and runs on BlackPill + W5500 too.
- `vr::net::Mqtt` on slow links: a pause inside a packet ends the connection only after `io_timeout_ms` without a byte (default 5 s); a broker that falls silent is found within 1.5 keep-alives even while the app keeps publishing.
- Fixed: `vr::net::Tcp::available()` was always 0 on ESP32 (lwIP has no FIONREAD in ESP-IDF's default configuration).
- `vr::net` on STM32 over a WIZnet W5500 Ethernet module on SPI: `vr::net::begin(vr::net::W5500{spi, cs})`, DHCP (with lease renewal), DNS, SNTP, `time()` / `gettimeofday()`, link changes through `on_change`. `vr::net::Tcp`, `vr::net::Udp` and `vr::net::resolve()` work the same on ESP32, STM32 and native. `examples/net_http` (now over `Tcp`) and `examples/net_time` run on BlackPill + W5500 too, checked in Simora's W5500 model.
- `vr::Pwm::set_hz()`: change a PWM timer's frequency at run time (channels on that timer move together, each keeps its duty). Arduino layer: `tone()` / `noTone()`.
- `vr::sleep` on STM32F4: `light()` in STOP mode (RTC wake-up timer, any pin), `deep()` in STANDBY (RTC, PA0).
- `vr::Settings` on STM32F4: a power-loss-safe store in the last two flash sectors; `examples/settings` runs on BlackPill too.
- `vr::net::sync_time()`, `time_synced()`, `unix_time()`: wall-clock time over SNTP; `examples/net_time` (runs in Simora with its SNTP and DNS services).
- `vr::format` / `vr::log`: length modifiers `h hh l ll j z t` (`%lld`, `%zu`, `%ld`). Before, `%lld` left its argument in place and a later `%s` crashed. +220 B flash on STM32.
- `examples/sleep` waits for the button to be released before deep sleep (a held wake pin wakes the chip at once) and has a second simulator scenario: the button ends the light sleep (GPIO wake-up) and the deep sleep (EXT0).
- CubeMX mode checked on STM32G0 and STM32L1 in the simulator (Simora `spikes/families`): console, `vr::Every`, Pin interrupts through the HAL EXTI callbacks.
- STM32 DMA paths (SPI from 32 bytes, UART receive ring) checked for the first time, on Simora's DMA model: tests/renode with DMA on passes 8/8 there.
- `examples/analog` runs in the simulator on BlackPill (Simora's STM32F4 ADC model; LED and servo PWM measured on the pins).
- Pin solver: board files for ESP32-C3-DevKitM-1 and ESP32-C6-DevKitC-1.
- `verino_sleep.h`: `vr::sleep::light`, `deep`, `reason` and `VR_KEEP` (ESP32, native); `examples/sleep`.
- `examples/ota`: over-the-air update with rollback protection, tested end to end in the simulator.
- Arduino layer: `analogWrite` and `analogWriteResolution` (PWM at 1 kHz through `vr::Pwm`).
- `verino_settings.h`: `vr::Settings`, values and strings kept across restarts (ESP32 NVS, native in memory); `examples/settings` with a simulation scenario across two restarts.
- Arduino layer: `noInterrupts()`/`interrupts()` now hold interrupts off (they did nothing), `yield()` yields on ESP32, `attachInterrupt`/`detachInterrupt` added. Templates: serial monitor speed and the ESP32 exception decoder.
- `verino_rtos.h`: `vr::Task`, `vr::Queue<T, N>`, `vr::Mutex`/`vr::Lock`, `vr::Signal` over FreeRTOS (ESP32, STM32 CubeMX with FreeRTOS) and the native backend; ms units, static memory, ISR-safe sends. `examples/rtos` uses it.
- `vr::Pin::begin()` returns `Err` (was `bool`); `vr::Every` no longer drifts when checked late; `vr::log::warn`.
- Fixed: `vr::delay_ms` could return early on ESP32 (100 Hz tick: `delay_ms(8)` after 0.8 ms); it now waits at least the time asked, also on STM32 with FreeRTOS. ESP32 templates and examples use a 1 ms tick.
- Simulator contract with Simora: `tools/hwcheck.py sim` raises drivers to the `sim` level from a Simora report; `pio run -t sim-board` / `tools/pins.py sim-board` write Simora's board file (ESP32).

- Repository rebuilt for design v0.4: Core prototype (`src/`), project pre-script, ESP32 pin solver with Espressif esp-gpio-tool data, design check, project template, `verino` skill, weather example for BlackPill F411 and ESP32-DevKitC.
- Native (host) backend with test hooks (`verino_native.h`): simulated clock and pins, I2C replay scripts, log capture; `tests/native` Unity suites with ASan + UBSan.
- `vr::format`: width, zero padding, `%X`, `%.Ns`; fixes for `INT_MIN` and NaN.
- Library manifests declare `"frameworks": "*"` so Verino and its drivers work in `platform = native` environments.
- `vr::Spi`, `vr::SpiDevice`, `vr::Uart` (non-blocking `read_line`) on ESP-IDF, STM32 (stand-alone and CubeMX mode) and native.
- `pins.h` bus constants are descriptors with pins (`vr::I2cBus{0, 21, 22}`); the backends no longer hard-code bus pins.
- STM32 stand-alone backend checks pins against an alternate-function table generated from stm32-data (`tools/update_stm32_af.py`).
- `examples/buses` (SPI flash ID, GPS lines) and `tests/cubemx_f411` (CubeMX-mode build check) built in CI.
- `chipdata/families.json` drives the pre-script: HAL header per series, stand-alone support per product line, board clock source and console. Generated `vr_hal.h`.
- Stand-alone mode on unsupported STM32 lines stops with an `#error` pointing to CubeMX mode; a missing pre-script is a clear build error.
- Fix: Nucleo-F411RE clock (no 25 MHz crystal; HSI with HSE→HSI fallback). Fix: CubeMX-mode SPI clock and EXTI edges on G0/L4.
- `tools/ioc.py` (gen/init/show): `.ioc` → `pins.h` (GPIO labels, bus descriptors), `verino_ioc.[ch]`, `main.c` USER CODE lines; `init` builds a CubeMX/CubeIDE project with PlatformIO using the project's own HAL config, startup and system file.
- CubeMX mode: RX/EXTI masks from the `.ioc`, HAL callbacks only when needed (`VR_IOC_NO_*_CALLBACK` opt-out), `micros()` from DWT when the HAL tick runs on a timer, L1 bus clocks.
- Pre-script finds `families.json` in libraries linked with `symlink://`.
- `vr::NoIrq` (interrupt-safe sections on ESP32, STM32 and native). STM32: one pin per EXTI line is enforced with a log line; a pin can use both edges.
- Pin solver: SPI and UART buses (`bus:` groups, `vr::SpiBus`/`vr::UartBus` in `pins.h`), Espressif checker signal names in the check file, IO_MUX pins preferred, required-signal checks. CI runs `espins-cli` (fails on errors only).
- FreeRTOS: per-bus mutexes with bounded waits (ESP32 SPI; STM32 CubeMX I2C/SPI/log), `delay_ms` yields in tasks; `tools/ioc.py` puts the app call into the default task when the `.ioc` has FreeRTOS; `examples/rtos`.
- ESP32 projects: pins are solved from `verino.yaml` before each build (`pio run -t pins` forces it). `vr::begin()` prints `VR_SELFTEST <driver> PASS|FAIL`. Template: `CMakeLists.txt` with `PROJECT_VER`, `[env:native]` and an example host test. `tests/e2e/run.sh` runs the skill flow in CI.
- Drivers: `tools/drivers.py` (search, fetch, sync, index, check) for the new verino-drivers repository; `drivers:` in `verino.yaml` and `pio run -t drivers`; vendored copies carry a `.verino-driver.json` stamp. Driver host tests moved to verino-drivers.
- `tools/harvest.py`: driver candidates from the Arduino index and the PlatformIO registry, licence read from each archive, one source per chip, port plan. `drivers.py`: drivers can require others (`verino.requires`), support libraries (`kind: support`).
- `vr::AnalogIn`: 12-bit `read_raw()` and calibrated `read_mv()` on ESP32 (esp_adc, eFuse) and STM32 stand-alone (ADC1, VREFINT); native `analog_set_mv`; `examples/analog`.
- `vr::Pwm`: duty in per mille; STM32 stand-alone on TIM channels generated from stm32-data (timers shared by frequency), ESP32 on LEDC; native `pwm_duty_permille` / `pwm_hz`.
- `vr::Counter` (rising, falling or both edges) and `vr::Encoder` (x4 quadrature), 32-bit values: STM32 stand-alone on timers (external clock mode, encoder mode), ESP32 on PCNT; native `pulses` / `quadrature`; `examples/knob`.
- `vr::Timer`: periodic callback in interrupt context, 1 Hz .. 100 kHz, `stop()` / `start()`; ESP32 gptimer, STM32 stand-alone timer update interrupt; native timers on the simulated clock and `native::advance_us`; `examples/timer`; `vr::hz()`.
- `tools/pinpicker.py` (`pio run -t pinpicker`): pick ESP32 pins by hand in a local page; checks with the solver's rules, saves `gpio:` into `verino.yaml`.
- Pin solver: an SPI bus above 40 MHz stays on its IO_MUX pins.
- Fixed: `library.json` exported no Espressif chip data, so an installed Verino could not solve pins.
- Arduino compatibility layer (`src/arduino/`, `custom_verino_arduino = yes`): Wire, SPI, Serial, pins, timing, F() and helpers; Adafruit BME280 builds unchanged; `examples/arduino_bme280`. `Pin::set_mode()`; `Spi::transfer` with `kNoPin` leaves CS alone; native `i2c_device()` register-file devices.
- CubeMX mode: `vr::Pwm` and `vr::Encoder` on the timers the `.ioc` sets to PWM Generation / Encoder Mode (`tools/ioc.py` writes `vr_ioc_tim`, `vr_ioc_tim_clock`, `vr_ioc_tim_pins`).
- `tests/renode`: STM32 register-level code on Renode's STM32F4 model (SPI loop, UART receive, Timer), CI job `renode`. Build switches `VR_SPI_DMA_MIN` (0xFFFFFFFF: no SPI DMA) and `VR_UART_RX_DMA` (0: RXNE interrupt).
- `vr::AnalogStream`: continuous ADC sampling into a ring by DMA (STM32 timer-triggered ADC1, ESP32 `adc_continuous`), `available` / `read` / `to_mv`; native `analog_set_wave`; `examples/stream`.
- STM32 stand-alone UART receive by circular DMA, without interrupts; ring size `VR_UART_RX_BUFFER` (default 256, was 128); RXNE interrupt when no stream is free.
- STM32 stand-alone SPI: transfers of 32+ bytes by DMA (polled, streams from the generated `kDmaSpi` routes), shorter ones by a register loop instead of the HAL SPI calls; SPI programs about 0.8 KB smaller.
- Capability tables `chipdata/caps/<chip>.json` (`tools/update_caps.py`, ESP-IDF `soc_caps.h` + stm32-data). Pin solver roles `pwm` (`hz:`), `dac`, `counter`, `encoder_a` / `encoder_b`, checked against the chip's LEDC, PCNT and DAC counts; pwm pins note their LEDC timer.
- `vr::AnalogOut`: 8-bit DAC output on ESP32 and ESP32-S2 (`write_raw`, `write_mv`); a compile-time error on chips without a DAC (`VR_HAS_DAC`); native `dac_raw` / `dac_mv`; `examples/dac`. `tests/families/expect_fail.sh` also checks that error.
- STM32 pin table split into bus, ADC and timer tables; programs without timers link no timer state. Weather on BlackPill: 14 820 → 14 444 B.
- CubeMX mode: `vr::AnalogIn` on the CubeMX ADC handles; `tools/ioc.py` exports ADC inputs and reports ADCs that user code runs (continuous, scan, DMA).
- `VR_I2C_TRACE`: I2C transactions in the log as replay-script lines; `tools/hwcheck.py` (upload, check the serial log, `TEST_REPORT.md`, promote drivers to `hardware`); `docs/hw-check.md`.
- ESP32: espressif32 8.0.0 (ESP-IDF 6.1) everywhere (change note 0007); builds are 16-18 KB smaller. The pin checker file is now `.pio/verino/<env>/pins.check.yaml`. The size scripts delete generated `sdkconfig.<env>` files first.
- Size benchmark: `bench/size/` (Verino, Arduino, CubeMX + HAL, ESP-IDF; weather app and blink), `bench/size/run.py`, CI workflow `size.yml` for every release.
- `vr::I2c::read` and `vr::I2cDevice::read`: a read without a register address first (Sensirion, BH1750, AHT20).
- Fix: ESP32 backend tables (`g_spi`, `g_i2c`, the analog stream ring) are constant-initialized again, so programs that do not use them drop them (weather on ESP32: RAM 15 760 → 14 616 B).
- `bench/size/run.py --max-growth` now checks RAM growth as well as flash.
- Phase C plan (`docs/plan/phase-c.md`, D-049): simulation moves to a separate repository; Verino keeps the `sim` level contract and the hardware rig.
- `vr::Pin::on_falling` / `on_rising` and `vr::Timer` accept callbacks without a context: `btn.on_falling([] { pressed = true; })`.
- `custom_verino_lto = yes` (STM32): link-time optimisation, weather on the BlackPill 14 448 -> 12 136 B. Off by default.
- `vr::net` (`#include <verino_net.h>`): Wi-Fi on ESP32 hardware, emulated Ethernet in a simulation build, simulated link on native; `examples/net_http` with a Simora scenario. Programs without it do not grow.
- `vr::net` reports a link drop at once (not after ESP-IDF's 120 s IP-lost timer); `examples/net_mqtt` with a Simora scenario.
- `vr::format`: `%.*s` (precision from the arguments).
- Fix: `vr::format` `%.Ns` read one byte past data that has no NUL within N bytes.
- `examples/button` with Simora scenarios for BlackPill and ESP32; the network link-loss scenario allows one retry period.
