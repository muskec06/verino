# 0039: The pin solver reads the drivers

- **Status:** proposed
- **Date:** 2026-12-30
- **Design version:** 0.4
- **Phase / task:** Phase C, from the owner's draft of an effect layer (after 0038)
- **Affects:** `tools/pins.py`, new `tools/pins_devices.py`, `tools/verino_pre.py`, `verino.yaml`

## What the design says

`verino.yaml` lists the devices, and next to them every pin with its role. The solver reads the pins only.

## What we need instead

`devices: [{name: flash, driver: w25q}]` is enough. The solver adds

- the bus, once for all devices on it: `I2C_MAIN` or `SPI_MAIN` unless the device says `bus: spi:display`. A UART belongs to one device and has its name;
- the pins of the driver's manifest (0038) as `<device>_<pin>`, so two of one driver keep apart (`FLASH_CS`, `LOG_CS`);
- optional pins (a reset line) when the device asks: `optional: [reset]`, or `optional: true` for all. pins.h names what was left out.

What `pins:` has already stays as written there, also in part: `{name: flash_cs, gpio: 5}` locks the pin and takes its role from the driver.
A driver that does not run on the board's family stops the solver with a sentence, before any build. The manifest comes from `lib/<driver>`, else from a clone of
verino-drivers that is there; nothing is downloaded. A driver found in neither is told, and its written pins are solved as before.

With devices, pins.h ends with the app's objects as comments (`//   vr::Pin led{pins::LED, vr::Output};`), and says for each driver which constants it takes.

## Why

A forgotten chip select or a wrong role showed up at compile time or not before the first run, and an app for another board needed its pin list again.

## Impact

A brief without `devices` gives the same bytes. One with `devices` and all pins written gets the same pins and the comments; one that wrote a driver's pin under another name than
`<device>_<pin>` gets a second pin: rename it. pins.h is solved again when a driver in `lib/` is newer.
Tried on an ESP32, an F411, the nRF52840, the i.MX RT1064 and the NuMicro M032; the comments, copied, compile with the compilers of the ESP32, F411, nRF52840 and M032.

## Questions for the design session

- Should `devices:` also stand for `drivers:`, so that a driver is named once?
