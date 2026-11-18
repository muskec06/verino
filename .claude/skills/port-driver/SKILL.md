---
name: port-driver
description: Port or write a sensor/actuator driver for Verino (I2C/SPI/UART device). Use when a project needs a device that is not in verino-drivers, when harvesting drivers from the Arduino or PlatformIO registries, or when the user asks to add a driver.
---

# Port a driver

## Search order (stop at the first good source)

1. `verino-drivers` (`index.json`).
2. Vendor platform-independent C driver (ST STMems_Standard_C_drivers, Bosch Sensortec APIs).
3. PlatformIO / Arduino libraries (Adafruit, SparkFun first).
4. ESP-IDF components (esp-idf-lib).
5. GitHub.

Only MIT, BSD, Apache-2.0 or zlib. Anything else: ask the user (AGENTS.md case 4). Keep the original copyright notice.

## Port path

| Source | Path |
| --- | --- |
| Vendor C driver | Copy sources unchanged; write a small C++ class that connects its read/write callbacks to `vr::I2cDevice` / `vr::SpiDevice`. Prefer the vendor's integer or `float` mode over `double`. |
| Arduino library | `compat`: build it unchanged against `verino/arduino_compat.h` (cheap, larger). `native`: rewrite on the Verino API (small, preferred for popular chips). |
| Datasheet only | Native driver from the register map; every register address and bit field gets a datasheet reference in a comment. |

## Mandatory (all four)

1. The driver is a PlatformIO library: `library.json` with name, version, licence and a `verino` section (`level`, `bus`, `i2c_addresses`, `io_voltage`).
2. It depends only on Verino Core (or the Arduino compat layer); no `esp_*` or `HAL_*` calls, unless marked `platforms: [espidf]`.
3. `examples/basic` builds for the ESP32 and STM32 example boards.
4. Licence is permissive and the original notice is kept.

## Recommended

`static constexpr const char* kName`; `bool begin()`; `std::optional<Measurement> read()`; units in names (`temperature_c`, `humidity_pct`, `pressure_pa`); verbs from the fixed list (`begin end read write write_read read_reg write_reg available flush set_* on_*`); `trigger()`/`ready()` for conversions longer than ~10 ms; `float` not `double`; `vr::format` not `printf`; static buffers, no heap; no waiting in interrupts; one host unit test on the native backend.

## Host test (native backend)

Pattern: `tests/native/test/test_bme280/` with `tests/native/bme280_reference.py`.

1. Write an **independent model** of the chip in Python from the datasheet (register map, compensation formulas in double precision). Never derive it from the driver under test.
2. Let the model print the **replay script** (`R 76 D0 > 60`, `W 76 F4 27`, SPI: `S 05 9F > EF 40 18`; grammar in `src/verino_native.h`) and the expected values. Use the datasheet's worked example when there is one.
3. The Unity test loads the script with `vr::native::script_load`, runs `begin()`/`read()`, compares with the model within a stated tolerance and ends with `script_done()` (every expected transaction happened, in order).
4. Add one failure case: wrong chip ID, NACK (`= nack`), or not ready.
5. **Mutation check** before calling the test done: break the driver on purpose (a constant, a bit shift), see the test fail, restore it.

Run: `cd tests/native && pio test -e native` (ASan + UBSan on).

## Verification level

`ported` (copied, builds in one project) → `build` (CI builds both chips) → `sim` (emulator test against an independent model, phase C) → `hardware` (ran on a board, the maintainer confirms) → `rig` (CI test rig). `sim` never counts as `hardware`. Measure flash/RAM with `pio run -t size` and write them into the manifest.
