# 0038: A driver's manifest says what it needs

- **Status:** proposed
- **Date:** 2026-12-30
- **Design version:** 0.4
- **Phase / task:** Phase C, from the owner's draft of an effect layer; only its manifest part
- **Affects:** `tools/drivers.py`, `library.json` of every driver in verino-drivers, `index.json`, the skill `port-driver`

## What the design says

`library.json` has a `verino` section with level, bus, addresses, voltage and chips. Which pins a driver takes and what it uses of Core stands only in its source.

## What we need instead

- `uses`: the parts of Core that the driver's own source names: `i2c`, `spi`, `uart`, `pin`, `delay`, `clock`, `irq.mask`, `log`; `arduino` for a driver on the Arduino layer
  (its I2C goes through `Wire`, `bus` names it). What it `requires` is counted in. `drivers.py needs <repo>` writes it, nobody types it.
- `pins`, written by hand: the constructor's pin names, each with a role of `tools/pins.py`, or `{"role": "output", "optional": true}` where the constructor can do without it.
  An SPI driver's chip select is `cs` with the role `spi_cs`. The bus lines belong to the bus and are not listed.
- `drivers.py check` reads the source again: it refuses an old or missing `uses`, a `vr::` name that its table does not know, pins that differ from the constructor's, a wrong
  `optional`, an unknown role. `index` and `info` show both keys.

## Why

The pin solver can then give a driver its pins from its name alone (the next step), and a reader sees before fetching that a driver holds interrupts off (`irq.mask`) or needs the
Arduino layer.

## Impact

No C++ changed. An own driver repository needs `drivers.py needs <repo>` once, and `pins` for drivers that take pins. Projects see the new keys at the next `fetch`.
The reader understands how our drivers are written (`vr::` spelled out, `vr::PinId` in a constructor in a header), not C++ in general.

## Questions for the design session

- None.
