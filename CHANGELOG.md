# Changelog

All notable changes are documented here. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## Unreleased

- Repository rebuilt for design v0.4: Core prototype (`src/`), project pre-script, ESP32 pin solver with Espressif esp-gpio-tool data, design check, project template, `verino` skill, weather example for BlackPill F411 and ESP32-DevKitC.
- Native (host) backend with test hooks (`verino_native.h`): simulated clock and pins, I2C replay scripts, log capture; `tests/native` Unity suites with ASan + UBSan.
- `vr::format`: width, zero padding, `%X`, `%.Ns`; fixes for `INT_MIN` and NaN.
- Library manifests declare `"frameworks": "*"` so Verino and its drivers work in `platform = native` environments.
- `vr::Spi`, `vr::SpiDevice`, `vr::Uart` (non-blocking `read_line`) on ESP-IDF, STM32 (stand-alone and CubeMX mode) and native.
- `pins.h` bus constants are descriptors with pins (`vr::I2cBus{0, 21, 22}`); the backends no longer hard-code bus pins.
- STM32 stand-alone backend checks pins against an alternate-function table generated from stm32-data (`tools/update_stm32_af.py`).
- `examples/buses` (SPI flash ID, GPS lines) and `tests/cubemx_f411` (CubeMX-mode build check) built in CI.
