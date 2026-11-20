# Review 2026-11-20: Arduino-ESP32 and Verino

What Arduino-ESP32 offers, where Verino stands against it, what Verino should take (as ideas; no code is
copied, see licence), and the evidence for a later "Why Verino" page and the GitHub launch text.

## Arduino-ESP32 today (checked 2026-11-20)

- Stable line 3.3.x on ESP-IDF 5.5; 4.0 (on ESP-IDF 6) is in pre-release (alpha and RC builds on the
  Espressif component registry). Verino already builds on ESP-IDF 6.1 (espressif32 8.0.0).
- Licence: LGPL-2.1.
- Chips: ESP32, S2, S3, C3, C5, C6, H2, P4 (and more). Feature set per chip in its documentation: ADC, DAC,
  GPIO, I2C, I2S, LEDC, RMT, SPI, UART, Timer, Touch, USB (OTG and serial), SDMMC, PSRAM, temperature sensor,
  Wi-Fi, Ethernet, BLE (Bluedroid and NimBLE), BT Classic, ESP-NOW, Matter, Thread, Zigbee; libraries for
  Preferences (NVS), file systems, OTA (Update, ArduinoOTA, HTTPUpdate), WebServer, HTTPClient, mDNS, camera.
- Its documentation says it cannot ensure continuous compatibility with the Arduino.cc core APIs.
- Its CI runs runtime tests, partly on Wokwi.

## Side by side

| Area | Arduino-ESP32 | Verino | Assessment |
| --- | --- | --- | --- |
| Size (same weather app, `bench/size`) | 308 640 B flash / 24 252 B RAM | 157 555 B / 15 232 B | Verino 51 % of the flash; on STM32F411 36 % (14 356 vs 39 500 B) |
| Fixed cost (blink) | 254 172 B | 135 159 B (plain ESP-IDF 131 863 B) | Verino adds ~3 KB to ESP-IDF; Arduino adds ~120 KB (precompiled core, all of it linked) |
| Base SDK | ESP-IDF 5.5 (stable) | ESP-IDF 6.1 | Verino is a thin layer, so a new IDF arrives with PlatformIO; Arduino waits for its own release |
| Chips | ESP32 family | ESP32 family and STM32 (stand-alone and CubeMX), same app source | Verino's main structural difference |
| API style | `String`, `std::function` callbacks, heap use common, mostly `bool`/`int` results | no hidden heap, `Err` and `std::optional`, units in names, callbacks with a context pointer | Verino is built for agents and for long-running devices |
| Timing | `delay()` = `vTaskDelay(ms / tick)`, 1 ms tick | `delay_ms` waits at least the time asked at any tick rate (change 0008) | measured in QEMU |
| RTOS | FreeRTOS C API directly | `verino_rtos.h` (Task, Queue, Mutex, Signal) and the C API | typed queues, ms units, ISR variants chosen for you, host-testable |
| Pins | board variant files (`pins_arduino.h`), the user picks pins | pin solver from a brief, checked with Espressif's esp-gpio-tool data; CubeMX `.ioc` on STM32 | Verino has 4 ESP32 board files (ESP32, S3, C3, C6 DevKits) against Arduino's hundreds |
| Drivers | the whole Arduino library ecosystem | `verino-drivers` (21 drivers, levels ported → rig) and Arduino libraries through the compatibility layer (proven with Adafruit BME280 + BusIO) | Arduino's biggest strength; Verino borrows it where the layer reaches |
| Testing | compile and runtime tests in its own CI | native backend (host tests with ASan/UBSan, simulated pins, I2C/SPI replay), Tezgah scenarios on QEMU/Renode with device models, `hwcheck.py` on boards, driver levels from those runs | Verino's second structural difference: the app is tested before a board exists |
| Network | WiFi, WebServer, HTTPClient, MQTT via libraries | `vr::net` (one call, reconnect events) + ESP-IDF's HTTP/MQTT/OTA clients; the same app runs on Tezgah's emulated Ethernet with HTTP and MQTT services | Arduino has more ready-made servers; Verino can test the network code in CI |
| Storage, OTA, BLE, sleep | Preferences, LittleFS/SD, Update/ArduinoOTA, BLE, esp_sleep | ESP-IDF APIs directly | gaps; see "Take" |
| Tooling | Arduino IDE, arduino-cli, PlatformIO (pioarduino) | PlatformIO only; Claude skill; generated `pins.h`, `board.yaml` | Arduino is easier for a first-day beginner |
| Licence | LGPL-2.1 | Apache-2.0 | for a closed-source product LGPL-2.1 asks that users can relink with a changed library; Apache-2.0 asks for notices only (not legal advice) |

## Changed now (from this review)

- Arduino layer: `noInterrupts()` / `interrupts()` were empty, so a library that protects shared data with
  them was silently unprotected; now they hold interrupts off through `vr::NoIrq` (not nested, as in
  Arduino). `yield()` was empty; on ESP32 it now yields to other tasks. `attachInterrupt` /
  `detachInterrupt` (RISING, FALLING, CHANGE) added through the pin's `vr::Pin`. Native test
  `test_arduino_core`.
- Templates: `monitor_speed = 115200`; ESP32 also `monitor_filters = esp32_exception_decoder` (backtraces as
  file:line, what Arduino users get from the exception decoder plugin).

## Take (ideas, written anew; Arduino-ESP32 code is LGPL and stays out)

| Plan | What | Why |
| --- | --- | --- |
| C-16 | `vr::Settings`: small key-value store (ESP32 NVS, native in memory, STM32 later on a flash page) | `Preferences` is one of the most used Arduino-ESP32 libraries; every product keeps calibration and Wi-Fi settings |
| C-17 | RGB LED driver (WS2812/SK6812 through ESP-IDF's RMT `led_strip`) | `rgbLedWrite`; the ESP32-S3-DevKitC-1 (a phase A board) has one on board |
| C-18 | OTA example from an HTTP(S) URL (`esp_https_ota`) with a Tezgah scenario that serves the image, and SNTP time | Arduino has Update/HTTPUpdate; Verino can test an update in CI, which Arduino users cannot |
| C-19 | `analogWrite` and `tone` in the Arduino layer through a `vr::Pwm` pool | the two most common calls the layer still refuses |
| C-20 | `vr::sleep`: deep and light sleep with timer and pin wake-up, wake reason | battery products; small over `esp_sleep` and STM32 STOP mode |
| C-21 | Board files for ESP32-C3, C6 and S3 DevKits (facts from Espressif's board documentation) | 2 board files is the weakest point of the pin solver against Arduino's variants |

Not taking: a `String` class (heap), `std::function` callbacks, wrappers for BLE, Matter, Zigbee, camera, USB
(ESP-IDF directly), Arduino IDE support (Verino needs the ESP-IDF build). These stay "use the SDK".

## Evidence for "Why Verino" and the launch text (later)

Measured and reproducible today (keep the commands next to each claim):

1. Half the flash of Arduino on ESP32, a third on STM32 (`bench/size`, CI on every release).
2. One app source for ESP32 and STM32, with or without CubeMX (`examples/weather`, `tests/families`).
3. Tested before the board exists: host tests (`pio test -e native`), simulation scenarios with device
   models and failing twins (Tezgah), hardware check with promotion levels (`hwcheck.py`).
4. Network code tested in CI: HTTP, MQTT, link loss, servers on the device, and a full OTA update with
   rollback protection (`examples/ota`) on Tezgah's emulated Ethernet; light and deep sleep with RTC memory
   (`examples/sleep`) in the simulator.
5. Timing that does what it says (`delay_ms` change 0008, measured), typed RTOS primitives.
6. Pins chosen and checked by tools (pin solver + Espressif's checker data; `.ioc` on STM32).
7. Agent-first: a brief to a flashed board through the Claude skill; deterministic tools for pins and flags.
8. Apache-2.0.

Still to measure before publishing: boot time to the app, RAM with Wi-Fi up, a driver count at `hardware`
level (needs A-12), and one comparison of a real Arduino library running unchanged through the layer on a
board.
