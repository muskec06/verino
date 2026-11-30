# 0013: The pin solver also solves STM32 stand-alone boards

- **Status:** applied-pending-review
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Simora S3-04d (workbench "auto" pins on BlackPill)
- **Affects:** design document → "ESP32 pin solver"; D-007 (ESP32 pins solved automatically), D-040 (caps)

## What the design says

D-007: ESP32 pins are solved automatically from Espressif's esp-gpio-tool data. STM32 pins are picked by hand
(board data in `chipdata/boards/blackpill_f411ce.yaml` said "tools/pins.py solves ESP boards only").

## What we need instead

`tools/pins.py` hands STM32 boards to `tools/pins_stm32.py` (same brief, same `Assignment`, same pins.h; pins.h
comments name the pin, `PB7`). Roles: output, input, input_irq, spi_cs, pwm, adc and the bus pins
(i2c, spi, uart); dac is refused from `chipdata/caps` (D-040), counter/encoder are not solved yet. The rules
come from data the backend already uses:

- header pins of the board, minus `taken` (new in the board YAML, each with its source: USB PA11/PA12, LSE
  crystal PC14/PC15), the console USART pins (families.json `log_uart`) and the on-board LED/button (given only
  on request); `weak_io` (PC13..PC15, sink ≤ 3 mA) gives a note and keeps outputs off them;
- the generated AF table `src/backends/stm32_af_<family>.h` for bus, ADC and timer pins;
- pwm: the timer `vr::Pwm::begin()` would take (its timer order, same-frequency sharing), one pin per timer
  channel; input_irq: one EXTI line per pin number.

`--check-yaml` stays ESP-only (Espressif's checker format).

## Why

Simora's workbench leaves simple parts on "auto"; on BlackPill the user had to pick pins by hand, with no check
for timer, ADC, EXTI or USB conflicts. The rules belong in a tool, not in prose ("the tool decides").

## Impact

New `tools/pins_stm32.py`, `tests/test_pins_stm32.py`; board YAML gains `taken` and `weak_io`;
`tests/test_boards.py` now expects the BlackPill to load. ESP results unchanged (tests/test_pins.py).
Other STM32 boards need a board YAML with a header to be solved.

## Questions for the design session

D-007 could become "pins are solved automatically on ESP32 (esp-gpio-tool) and STM32 (AF table)".
