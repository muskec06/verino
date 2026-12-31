# 0041: A driver is named once, and the pin solver runs on every platform

- Status: proposed
- Date: 2026-12-31
- Design version: 0.4
- Phase / task: Simora plan 38/02
- Affects: tools/drivers.py, tools/pins.py, tools/pins_stm32.py, tools/pinpicker.py, tools/verino_pre.py (and its copy in template/), chipdata/boards/nucleo_f401re.yaml, examples/button

## What the design says

`verino.yaml` lists drivers under `drivers:`; `pio run -t drivers` copies them. The build solves the pins on the ESP32 family. Change note 0039 added `devices:`
and asked: should `devices:` also stand for `drivers:`?

## What we need instead

1. `pio run -t drivers` copies the drivers that `devices:` names as well. `drivers:` stays for a driver without a device; a brief that has both gives what it gave.
   - A driver under `drivers:` that lib/ does not have stops the build, as before.
   - A device's driver that lib/ does not have is told, and the build goes on: it may come from `lib_deps`. A folder in lib/ that this tool did not fetch is left as it is.
2. `pio run -t pins` and `-t sim-board` exist on every platform (`custom_verino_pins = auto`, the default). The build solves an outdated `include/pins.h` when the brief names
   the environment's board; a brief for another board, a board the solver does not know and a hand-written `pins.h` are left alone. `-t pinpicker` stays with the ESP32 family.
3. `gpio: onboard`: the board's own LED (`output`, `pwm`) or button (`input`, `input_pull`, `input_irq`), from `onboard:` of the board file. `pins.h` says its name and whether
   it is active high or low. Without the word the solver still keeps these pins for the board. On STM32 boards `gpio: PC13` is accepted now; it was refused as "user button B1".

A version pin under `drivers:` is not part of this: the tool takes what the checkout of verino-drivers holds, and `.verino-driver.json` names the commit.

## Why

The template named `bme280` under `devices:` only, so its first `pio run -t drivers` copied nothing. Three boards' `pins.h` of `examples/button` were written by hand,
because the solver could not give them the button.

## Impact

- API: none. Briefs of before give the same `pins.h`.
- A project on STM32, nRF52, i.MX RT or NuMicro with a `verino.yaml` for its board and no `include/pins.h`, or a generated one older than the brief, gets it solved at the next build.
  `custom_verino_pins = off` stops that.
- Cost: none in the firmware.
- Checked by builds of one brief without `drivers:` (a BME280 and the board's LED) on esp32dev, NUCLEO-G071RB, nRF52840 DK and NuMaker-M032SE; not on a board.

## Questions for the design session

- Should `output` named `led` take the on-board LED without the word? It would change the pins of existing briefs, so it does not today.
