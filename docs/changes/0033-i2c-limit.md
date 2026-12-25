# 0033: a driver limits the speed of its I2C bus

- **Status:** applied-pending-review
- **Date:** 2026-12-25
- **Design version:** 0.4
- **Phase / task:** Simora 23/03 (I2C clock rate)
- **Affects:** `vr::I2c`, `vr::I2cDevice`, drivers of 100 kHz parts

## What changed

`Err I2c::limit(uint32_t max_hz)` and `I2cDevice::limit()`: the bus runs at `max_hz` from the next transfer on when it was faster. `uint32_t I2c::hz() const`.

## Why

`vr::I2c` starts at 400 kHz. The data sheets of the PCF8574 (also behind most character displays) and of the SCD40/41 allow 100 kHz at most. Their drivers did
not say so, and nothing in the product showed it: such parts often answer at 400 kHz on the desk and fail in the cold or on a long cable. The author of the driver
has read the data sheet, so the driver sets the limit, not the user.

## Impact

- One slow part makes its whole bus slow. A display that needs 400 kHz belongs on the other bus.
- ESP-IDF keeps the speed per device: its handles are made again at the next transfer.
- CubeMX mode does not change the unit: `Err::Invalid` when it is set faster, or when the speed is not known (units with TIMINGR).

## Questions for the design session

- None.
