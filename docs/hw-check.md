# Hardware check (task A-12)

What the maintainer does with a board on the desk; the rest is automatic. One run per board.

## Wiring (examples/weather)

| Part | ESP32-DevKitC | BlackPill F411CE | Nucleo-F411RE |
| --- | --- | --- | --- |
| BME280 (0x76) and SSD1306 (0x3C) SDA / SCL | see `examples/weather/boards/esp32dev/pins.h` | PB7 / PB6 | PB9 / PB8 (check `pins.h`) |
| Button to GND | BTN in `pins.h` | PA0 (KEY) | PC13 (B1) |
| LED | on board | PC13 | PA5 (LD2) |
| Log (115200) | the USB port | USART1 TX = PA9 through a USB-serial adapter (its RX to PA9, GND to GND) | USART2 through the ST-LINK USB |

Power the sensors from 3.3 V. Read the `pins.h` of your board first: it is the source of truth.

## Run

```bash
# PlatformIO's Python has pyserial and PyYAML
~/.platformio/penv/bin/python tools/hwcheck.py run examples/weather -e esp32dev --trace
~/.platformio/penv/bin/python tools/hwcheck.py run examples/weather -e blackpill_f411ce --port /dev/ttyUSB0 --trace
```

The tool uploads, reads the log for 25 s, asks you to press the button when the first reading is in,
then asks two yes/no questions (LED blinking, OLED content). It writes
`examples/weather/hwcheck-out/<env>/`: `TEST_REPORT.md`, `report.json`, `serial.log` and, with
`--trace`, `i2c-<env>.txt`: every I2C transaction of the run in the replay-script format, which a native
test can load with `vr::native::script_load` to repeat the exact session on the host.

Upload problems: ESP32 needs BOOT held on some boards; BlackPill uploads through ST-LINK (SWD) by default
(`upload_protocol` in `platformio.ini`), or DFU with BOOT0 high.

## Record

When `TEST_REPORT.md` says PASS and you watched the run:

```bash
python tools/hwcheck.py promote examples/weather/hwcheck-out/esp32dev/report.json --drivers ../verino-drivers --confirm
python tools/drivers.py index ../verino-drivers
```

This puts BME280 and SSD1306 at the `hardware` level with the board, date and Verino commit in
`library.json`. Send the report folder (or paste `TEST_REPORT.md`) so the failures, if any, can be
turned into fixes and native tests.
