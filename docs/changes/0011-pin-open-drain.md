# 0011: vr::Pin gets an OpenDrain mode

- **Status:** applied-pending-review
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Simora S3-04b step 5 (DS18B20) / S3-04c
- **Affects:** design document → Core API, `vr::Pin`; `PinMode` in `src/verino.h`

## What the design says

`vr::Pin` modes are Output, Input, InputPullup and InputPulldown; a pin changes direction with `set_mode()`.

## What we need instead

`enum PinMode { Output, Input, InputPullup, InputPulldown, OpenDrain }`. OpenDrain: `low()` pulls the line low,
`high()` releases it (internal pull-up on, an external one may add to it), `read()` returns the line level.
`begin()` releases the line before the output stage is enabled. ESP-IDF: `GPIO_MODE_INPUT_OUTPUT_OD` with the
pull-up; STM32Cube: `GPIO_MODE_OUTPUT_OD` with the pull-up; MCUXpresso (i.MX RT): direction switching (output at
0 to pull low, input to release); native: like an input with pull-up that `low()` pulls down.

## Why

1-Wire (DS18B20) needs the master to pull the line low for 1-15 us and release it, many times per byte.
`set_mode()` runs `gpio_config()` on ESP-IDF, which is too slow for those slots. Open drain is the usual
hardware answer (Arduino's OUTPUT_OPEN_DRAIN); with it the 1-Wire driver needs no chip code.

## Impact

Additive: existing code is unchanged. Native test `test_pin_open_drain_idles_released`. The Simora QEMU GPIO
model honours the pad driver bit (open drain released = the outside level). CubeMX mode (stm32cube_ioc) takes
the pin configuration from the .ioc as before.

## Questions for the design session

Should the Arduino layer map `OUTPUT_OPEN_DRAIN` to it?
