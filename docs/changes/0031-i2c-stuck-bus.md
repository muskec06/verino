# 0031: vr::I2c frees a stuck bus

- **Status:** applied-pending-review
- **Date:** 2026-12-24
- **Design version:** 0.4
- **Phase / task:** Simora 18/02 (a stuck I2C bus)
- **Affects:** vr::I2c on stand-alone STM32, nRF52840 and i.MX RT1064

## What the design says

Nothing: a transfer that finds the bus busy ends with an error, every time, until the board loses its power.

## What we need instead

- When a transfer fails and the I2C unit still reports a busy bus (nRF52840: SDA still reads low; i.MX RT: any error but a NACK), the backend
  takes both pins as open-drain GPIOs, sends up to nine clocks until SDA is high, then a STOP (NXP UM10204, 3.1.16; `src/backends/i2c_free.h`,
  shared by all backends), and sets the unit up again.
- The transfer is sent once more if the bus was already busy before it. One that broke off in the middle is not repeated: a write may have had
  its effect, so the application gets the error.
- One log line per bus until it works again: `i2c1: the bus was stuck, freed` or `i2c1: SDA stays low` (a short, which no clock ends).

## Why

A watchdog reset or a flash download in the middle of a read leaves the sensor waiting for clocks, with SDA low. The chip restarts, the sensor
does not, and the product looks dead until somebody pulls the plug.

## Impact

Nothing on a bus that works. `vr::I2c` is taken to be the only master: with a second one, a busy bus would be cleared under its feet. ESP32
family: nothing changes, since ESP-IDF's driver clears a busy bus itself (`s_i2c_master_clear_bus`). CubeMX projects keep the old behaviour,
since the pins belong to CubeMX there. Checked in Simora on eight STM32 families (F1, F4, F7, G0, G4, C0, L4, H7), the nRF52840 and the i.MX
RT1064 with failing twins, not on a real board.