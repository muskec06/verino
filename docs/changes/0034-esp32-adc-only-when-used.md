# 0034: ESP-IDF's ADC driver only in programs that use it

- **Status:** applied-pending-review
- **Date:** 2026-12-27
- **Design version:** 0.4
- **Phase / task:** found by a project that uses Verino
- **Affects:** `vr::AnalogIn`, `vr::AnalogStream` on the ESP32 family; decision D-035 in `docs/design/decisions.yaml`

## What changed

The code of both classes moved from `src/backends/espidf.cpp` to `src/backends/espidf_adc.ipp`: inline functions that `verino.h` includes, as `verino_can.h` does with its
driver. The API is the same. The design check refuses an `esp_adc/` include in any `.cpp` file.

## Why

The linker takes a library member as soon as an object file names it, before it drops unused functions. `espidf.cpp` is in every program and named the ADC driver, so
`esp_adc` was in every program too, and with it `adc_hw_calibration()`, a constructor that ESP-IDF runs before `main()` on all chips but the ESP32 and S2. When the chip's
eFuse holds no calibration it converts and waits for the result in a loop without a limit (`read_cal_channel()` in `adc_hal_common.c`): on an emulator without an ADC the
program never starts.

## Impact

Not breaking. A program without analog inputs gets smaller (ESP-IDF 6.1.1, `pio run`): ESP32-C3 166460 to 158062 bytes of flash, ESP32-S3 187365 to 179553. A program that
uses one of the classes still calibrates before `main()`; so does one that opts into the Arduino layer, whose `analogRead()` is in the build.
