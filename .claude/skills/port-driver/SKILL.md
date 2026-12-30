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

1. The driver is a PlatformIO library: `library.json` with name, version, licence, a dependency on `verino` and a `verino` section (`level`, `bus`, `i2c_addresses` for I2C, `io_voltage`, `chips`). `pins` names each pin of the constructor with a role of `tools/pins.py` (`"busy": "input"`, `"reset": {"role": "output", "optional": true}`; an SPI driver has `"cs": "spi_cs"`); `uses` is written by `tools/drivers.py needs <repo>`. Write `vr::` out, the tool reads the names.
2. It depends only on Verino Core (or the Arduino compat layer); no `esp_*` or `HAL_*` calls, unless the driver is bound to one SDK (`"sdk": "espidf"` or `"stm32cube"` in the `verino` section). Unchanged vendor code is listed in `"vendored": ["src/st"]` and keeps its `LICENSE` and `UPSTREAM_COMMIT` next to it.
3. `examples/basic` builds for the ESP32 and STM32 example boards.
4. Licence is permissive and the original notice is kept.

## Recommended

`static constexpr const char* kName`; `bool begin()`; `std::optional<Measurement> read()`; units in names (`temperature_c`, `humidity_pct`, `pressure_pa`); verbs from the fixed list (`begin end read write write_read read_reg write_reg available flush set_* on_*`); `trigger()`/`ready()` for conversions longer than ~10 ms; `float` not `double`; `vr::format` not `printf`; static buffers, no heap; no waiting in interrupts; one host unit test on the native backend.

## Host test (native backend)

Pattern (verino-drivers): `tests/models/<chip>.py` writes `tests/native/test/test_<chip>/expected.h`; examples `bme280`, `lis3dh`, `ssd1306`. CI runs every model with `--check`, so model and test cannot drift apart.

1. Write an **independent model** of the chip in Python from the datasheet (register map, compensation formulas in double precision). Never derive it from the driver under test. Say in the model which parts are recorded from the driver (e.g. an init sequence) rather than derived.
2. Let the model write the **replay script** (`R 76 D0 > 60`, `W 76 F4 27`, SPI: `S 05 9F > EF 40 18`; grammar in `src/verino_native.h`) and the expected values. Use the datasheet's worked example when there is one.
3. The Unity test loads the script with `vr::native::script_load`, runs `begin()`/`read()`, compares with the model within a stated tolerance and ends with `script_done()` (every expected transaction happened, in order).
4. Add one failure case: wrong chip ID, NACK (`= nack`), or not ready.
5. **Mutation check** before calling the test done: break the driver on purpose (a constant, a bit shift), see the test fail, restore it.

Run: `cd tests/native && VERINO_DIR=/path/to/verino pio test -e native` (ASan + UBSan on).

## Verification level

`ported` (copied, builds in one project) → `build` (CI builds both chips) → `sim` (emulator test against an independent model, phase C) → `hardware` (ran on a board, the maintainer confirms) → `rig` (CI test rig). `sim` never counts as `hardware`. In verino-drivers, `tests/hw/run.sh --write <name>` builds `examples/basic` for both boards and writes flash/RAM into `library.json`.

A run on a real board with `-DVR_I2C_TRACE` logs every transaction as a replay-script line; `tools/hwcheck.py` saves them as `i2c-<env>.txt`. Load that file in a native test to repeat the exact session (real calibration data, real timing of errors) next to the model-based tests.

## Check and publish

`python tools/drivers.py check <verino-drivers>` enforces the four mandatory rules, `uses` and `pins`, and that `index.json` is current (`tools/drivers.py index <repo>` rewrites it). A new driver made inside a project stays in that project's `lib/`; offering it to verino-drivers is a PR, which needs the user's yes.
