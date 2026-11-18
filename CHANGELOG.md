# Changelog

All notable changes are documented here. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## Unreleased

- Repository rebuilt for design v0.4: Core prototype (`src/`), project pre-script, ESP32 pin solver with Espressif esp-gpio-tool data, design check, project template, `verino` skill, weather example for BlackPill F411 and ESP32-DevKitC.
- Native (host) backend with test hooks (`verino_native.h`): simulated clock and pins, I2C replay scripts, log capture; `tests/native` Unity suites with ASan + UBSan.
- `vr::format`: width, zero padding, `%X`, `%.Ns`; fixes for `INT_MIN` and NaN.
- Library manifests declare `"frameworks": "*"` so Verino and its drivers work in `platform = native` environments.
