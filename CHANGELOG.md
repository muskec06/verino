# Changelog

All notable changes are documented here. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## Unreleased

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
