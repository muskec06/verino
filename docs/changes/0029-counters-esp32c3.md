# 0029: vr::Counter and vr::Encoder on the ESP32-C3

- **Status:** applied-pending-review
- **Date:** 2026-12-24
- **Design version:** 0.4
- **Phase / task:** Simora 15/01 (every feature on every board)
- **Affects:** counter and encoder on chips without PCNT; tools/pins.py

## What the design says

Counter and Encoder use PCNT on the ESP32 family; the ESP32-C3, which has none, refuses them at begin().

## What we need instead

The software counting that the i.MX RT1064 has (GPIO edge interrupts) moves to src/backends/soft_counter.h and serves the ESP32-C3 too:
4 counters and 2 encoders. The pin solver accepts `counter`, `encoder_a` and `encoder_b` there up to those numbers.

## Why

A knob or a fan's tachometer sends a few hundred edges a second at most, and every app on a C3 had to write the same interrupt code.

## Impact

Each edge costs an interrupt, and there is no glitch filter: a pulse train faster than the interrupts can follow loses counts. Checked in
Simora with formulas and failing twins (counter, encoder and fan tachometer on three C3 boards). Not measured on a real board, so no rate is given.
