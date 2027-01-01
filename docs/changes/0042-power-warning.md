# 0042: A warning before the power goes

- Status: proposed
- Date: 2027-01-01
- Design version: 0.4
- Phase / task: Simora plan 43/01
- Affects: src/verino_power.h, src/power.cpp, src/verino_native.h (`set_supply_mv`), examples/power

## What the design says

Nothing. An app that wants to save its count when the battery runs out writes registers of its own for each chip.

## What we need instead

```cpp
vr::power::warn(2400, [] { heater.low(); });      // the chip's lowest level that is at least 2.4 V; the callback runs in the interrupt
if (vr::power::fell()) cfg.set("count", count);   // in the loop: once per fall
```

- `fell()` also looks, once a second at most, whether the supply is back, and then warns again at the next fall. `low()`, `level_mv()` and `off()` complete it.
- A chip without a detector, or without such a level, answers `Err::Invalid`: the STM32C0, the G030 and G070, the STM32L1, the i.MX RT, the ESP32-C5 and C6.
- The interrupt handler (`PVD_IRQHandler` and the like) is in the header, as one copy for the linker: a program that does not include `verino_power.h` keeps its own handler and pays nothing.

## Why

Three things differ from chip to chip, and each loses the value without a word:

- nRF52840: while the comparator is on and VDD is below it, the flash controller writes nothing. Verino switches it off at the warning.
- ESP32 family: ESP-IDF has one level, and its handler restarts the chip there. Verino takes the detector over: a warning at the level asked for, with flash and radio left on, then ESP-IDF's settings with
  the chip's own reset at the lowest level. Radio calibration and flash writes below the module's specified voltage stay the designer's risk, as before.
- M031: the detector's flag comes at both edges, and its registers are locked.

## Impact

- API: new header, nothing changed. Programs without it: the same size.
- Checked in Simora with a falling supply on the F411, F103, G071, L476, G474, F767, H743, nRF52840, M032, ESP32, S3 and C3, and on the C071, which refuses; not on a board. The levels are the data sheets' typical values.

## Questions for the design session

- Should `vr::Settings` offer a value that is kept in RAM and written by the warning itself?
