# 0016: Arduino layer: setup()/loop() sketches and analogRead

- **Status:** applied-pending-review
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Phase C / Arduino examples (maintainer's request, 2026-11-30)
- **Affects:** decision D-046 in `docs/design/decisions.yaml` (Arduino compatibility layer)

## What the design says

D-046: the layer covers Wire / SPI / Serial / pins / timing so that Arduino libraries build unchanged; the
app keeps `VR_APP()` and binds Wire and SPI to Verino buses.

## What we need instead

1. A sketch may use `setup()` and `loop()` without `VR_APP()`. `arduino_compat.cpp` supplies a weak entry
   point per backend (`app_main` on ESP-IDF, `main` on STM32 and i.MX RT, `vr_app_main` in CubeMX mode): Core
   start, `setup()` once, then `loop()` and `yield()` for ever. On ESP-IDF it rests 1 ms every 100 ms so a
   `loop()` that never waits does not starve the idle task on a single-core chip. `setup`/`loop` are weak
   references, so a program with `VR_APP()` is unchanged (its strong entry point wins).
2. `analogRead(pin)` and `analogReadResolution(bits)`: a `vr::AnalogIn` per pin from a pool of
   `VR_ARDUINO_ADC` (8), the 12-bit raw value scaled to 10 bits by default (as on AVR), -1 on failure.

Also fixed on the way (ESP-IDF backend, not the layer): `Pin::on_falling` then `on_rising(nullptr)` (what
`attachInterrupt(..., FALLING)` does) switched the GPIO to a rising edge with no handler. The backend now keeps
both callbacks per pin and sets NEGEDGE, POSEDGE, ANYEDGE (one dispatcher) or off.

## Why

Most Arduino code people bring is a sketch, not a library; without the entry point and `analogRead` the
classic examples do not build. `examples/arduino_basics` (setup/loop, pinMode, analogRead, analogWrite,
attachInterrupt, tone, Serial, millis) passes in Simora on the BlackPill, ESP32 and ESP32-C3 with twins.

## Impact

No cost for programs without `custom_verino_arduino`. With it: the entry point is a few dozen bytes and the
ADC pool `8 * sizeof(vr::AnalogIn)` of RAM. Native test `test_analog_read` (env `native_arduino`).

## Questions for the design session

- Should D-046 name the sketch entry point and `analogRead`, and is 10 bits the right default (Arduino-ESP32
  defaults to 12)?
