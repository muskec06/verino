# 0017: Arduino layer: an overridable Print::write and a fixed-size String

- **Status:** proposed
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Phase C / Arduino examples (maintainer's request, 2026-11-30)
- **Affects:** decisions D-012 (C++ policy: no virtual in Core) and D-046 (Arduino layer "without vtables or heap")

## What the design says

D-012: Core is strict, no `virtual`. D-046: the Arduino layer works without vtables or heap; Print and Stream
take a writer and a reader function pointer.

## What we need instead

1. `Print::write(uint8_t)` and `Print::write(const uint8_t*, size_t)` are `virtual` (plus `availableForWrite`
   and `flush`), as in Arduino's Print. The writer-pointer constructor stays (Serial uses it).
2. `String` (`src/arduino/WString.h`) with the common Arduino members, stored in the object: at most
   `VR_ARDUINO_STRING_MAX` (63) characters, longer results cut, `truncated()` says so. No heap.
3. `src/arduino/util/delay.h` (AVR's `_delay_ms`/`_delay_us`) and `#ifndef` guards on the `pgm_read_*` /
   `PROGMEM` macros, because Adafruit SSD1306 includes the AVR header and defines `pgm_read_byte` itself on
   chips it does not know (ESP-IDF does not define `ESP32`).

## Why

Adafruit GFX (and every display library built on it) derives from Print and overrides `write(uint8_t)`; with
a non-virtual Print its text never reaches the display. GFX also declares `getTextBounds(const String&)`, so
it does not compile without a String. `examples/arduino_oled` (unchanged Adafruit SSD1306 2.5.13 and GFX
1.12.1, both BSD) passes in Simora on BlackPill (20 544 B flash), ESP32 (181 747 B) and ESP32-C3 (190 122 B).

## Impact

- `python tools/design_check.py` reports D-012 `fail` on `src/arduino/Print.h` (the two virtual functions)
  until the design decides. Only programs with `custom_verino_arduino = yes` compile the layer; Core and
  drivers are unchanged.
- Cost with the layer on: one vtable for Print-derived objects (Serial: a few bytes). BlackPill
  arduino_basics 13 520 -> 13 616 B, arduino_bme280 21 260 -> 21 368 B.
- Native tests: `test_print_subclass_and_string` (env `native_arduino`).

## Questions for the design session

- Exempt `src/arduino/` from D-012's `virtual` rule (the layer copies Arduino's class shapes), or keep the
  fail listed as a known deviation?
- Is a fixed-size String acceptable, or should the layer allow heap for String only?
