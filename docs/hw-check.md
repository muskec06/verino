# Hardware check (task A-12)

What the maintainer does with a board on the desk; the rest is automatic. One run per board.

## Wiring (examples/weather)

| Part | ESP32-DevKitC (`esp32dev`) | BlackPill F411CE (`blackpill_f411ce`) | Nucleo-F411RE (`nucleo_f411re`) |
| --- | --- | --- | --- |
| BME280 (0x76) and SSD1306 (0x3C), SDA / SCL | GPIO21 / GPIO22 | PB7 / PB6 | PB9 (D14) / PB8 (D15) |
| Button | GPIO0: the BOOT button on the board | PA0: the KEY button on the board | PC13: the blue B1 button |
| LED | GPIO2: on board on DOIT-style clones; the original DevKitC has no user LED, so add an LED + 330 Ω to GND | PC13 (on board) | PA5, LD2 (on board) |
| Log, 115200 baud | the USB port | USART1 TX = PA9 through a USB-serial adapter (adapter RX to PA9, GND to GND) | USART2 through the ST-LINK USB |

Most BME280 and SSD1306 breakout boards already have I2C pull-ups. The BME280 must answer at 0x76
(SDO to GND); boards set to 0x77 need the solder jumper changed. The files `examples/weather/boards/<env>/pins.h` are the source of truth.

Power the sensors from 3.3 V.

## Run

```bash
# PlatformIO's Python has pyserial and PyYAML
~/.platformio/penv/bin/python tools/hwcheck.py run examples/weather -e esp32dev --trace
~/.platformio/penv/bin/python tools/hwcheck.py run examples/weather -e blackpill_f411ce --port /dev/ttyUSB0 --trace
~/.platformio/penv/bin/python tools/hwcheck.py run examples/weather -e nucleo_f411re --trace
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

## Phase B features not yet run on a chip

Built for every board and tested on the native backend, but never run on silicon. `tests/renode` runs part
of the STM32 code on Renode's STM32F4 model (CI job `renode`): the SPI register loop (8 .. 70 000 bytes),
UART receive through the RXNE ring and the Timer interrupt pass there. Renode (1.15.3 and 1.17.0) models neither SPI TX
DMA, UART DMA nor the F4 ADC, so the DMA paths and AnalogIn / AnalogStream still need this table. (Simora adds
an F4 ADC model, PWM measurement and a DMA model: `examples/analog` passes there, and tests/renode with DMA on
passes 8/8 there (SPI DMA from 32 bytes, the UART receive ring). AnalogStream (timer-triggered ADC) still needs
the board. CubeMX mode on STM32G0 (Nucleo-G071RB) and STM32L1 (L152 Discovery) runs there too: console,
`vr::Every` timing and Pin interrupts through the EXTI callbacks, Simora `spikes/families`.)
Check them in the same session, each with its example, before calling Phase B done:

| Feature | How | Expected |
|---|---|---|
| `vr::AnalogIn` / `vr::Pwm` | `examples/analog`, pot on POT, LED on LED | log follows the pot; LED brightness and servo angle follow it |
| `vr::Counter` / `vr::Encoder` | `examples/knob` | knob steps change the LED in 20 steps; pulses per second match the source |
| `vr::Timer` | `examples/timer` | LED blinks at 1 Hz (2 Hz toggles); ticks and millis stay within 1 per second |
| `vr::Partition` | `examples/partition` (ESP32 family) | after two restarts: 8 records, record 7 holds 49, written twice ff0f00, outside refused; again after a power cycle: 0 records and a new round |
| `vr::AnalogOut` | `examples/dac` (ESP32) | ramp in 100 mV steps on a multimeter; 1 Hz sine on a scope |
| `vr::AnalogStream` (B-08c) | `examples/stream`, pot on SIGNAL; then a 50 Hz signal (or touch the pin) | 20000 samples/s each second; min = max ± noise on the pot, spread on the signal |
| STM32 UART receive by DMA (B-08b) | `examples/buses` (its `vr::Uart` with RX; TX wired to RX, or a USB-serial adapter), 115200 and 921600 baud, a few KB sent | every byte arrives in order while the program reads at least once per ring (256 B) |
| STM32 SPI (register loop + DMA, B-08) | `examples/buses` with MOSI wired to MISO; a transfer of 32+ bytes takes the DMA path | read data equals written data at 1, 8 and 21 MHz; no timeout |

## Simulator level (`sim`)

A passing Simora run raises drivers to `sim` without a board:

```bash
python tools/pins.py sim-board verino.yaml --out sim/board.yaml     # or: pio run -t sim-board
simora run sim/scenario.yaml                                         # board: board.yaml
python tools/hwcheck.py sim examples/weather .simora/scenario/report.json --driver bme280 --drivers ../verino-drivers
python tools/drivers.py index ../verino-drivers
```

`sim` never replaces `hardware`: it records engine, Simora and model versions under `verino.sim`, and a driver already
at `hardware` or `rig` keeps its level.
