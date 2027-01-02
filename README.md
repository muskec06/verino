# Verino

**A light Arduino-like C++ layer on ESP-IDF and STM32Cube (and on the nRF52840 and i.MX RT1064), built so an agent can take a firmware project from one sentence to a flashed board.**

> **Status: phase A, pre-alpha.** The Core is a measured prototype; APIs and file formats will change. Nothing is released yet.

```cpp
#include <verino.h>
#include <bme280.h>
#include "pins.h"                 // generated: tools/pins.py (ESP32) or tools/ioc.py (STM32 CubeMX)

vr::I2c i2c{pins::I2C_MAIN};      // Core peripherals start by themselves
Bme280  env{i2c, 0x76};
vr::Pin led{pins::LED, vr::Output};

VR_APP() {
  if (!vr::begin(env)) vr::log::error("no sensor");
  vr::Every blink{500}, sample{1000};
  for (;;) {
    if (blink) led.toggle();
    if (sample)
      if (auto m = env.read()) vr::log::info("%.1f C", m->temperature_c);
  }
}
```

The same file builds for ESP32, STM32, nRF52840 and i.MX RT1064; on STM32 with or without CubeMX.

## Why

- **Small.** Same weather-station app (BME280, SSD1306, button, LED, log) on STM32F411: Arduino 39 500 B, CubeMX + HAL 31 660 B, Verino 14 356 B flash. ESP32 (ESP-IDF 6.1): Arduino 308 640 B, Verino 157 555 B. Measured with PlatformIO in [`bench/size`](bench/size/README.md); CI repeats it for every release.
- **Agent-first.** Units in names (`temperature_c`), one verb list, `std::optional` reads, no hidden heap, deterministic tools for pins and flags. Claude asks only for the brief, irreversible steps, safety and licences.
- **On the vendor SDK.** ESP-IDF and STM32Cube stay underneath; Wi-Fi and BLE are used directly; `verino_rtos.h` covers tasks, queues, mutexes and signals (FreeRTOS stays available underneath); `verino_settings.h` keeps settings across restarts; `verino_partition.h` reads and writes a raw flash partition (ESP32); `verino_sleep.h` covers light and deep sleep.

## How it works

| Step | Tool |
| --- | --- |
| Brief and chip | `verino.yaml`, `template/` |
| Pins | ESP32: `tools/pins.py` + Espressif [esp-gpio-tool](https://github.com/espressif/esp-gpio-tool) checker · STM32: `.ioc` + CubeMX |
| Drivers | `verino-drivers`, vendor C drivers, PlatformIO/Arduino libraries |
| Build, test, upload | PlatformIO (`pio run`, `pio test -e native`, `pio run -t upload`) |

Claude Code users install the skill in `skills/verino/`.

## Try the example

```bash
pip install platformio pyyaml
cd examples/weather && pio run                         # BlackPill F411 and ESP32-DevKitC
python ../../tools/pins.py solve ../briefs/greenhouse-s3.yaml
```

## Documentation

[Architecture](docs/architecture.md) · [Phase A plan](docs/plan/phase-a.md) · [Decisions](docs/design/decisions.yaml) · [ADRs](docs/adr/) · [Design sync](docs/design-sync.md) · [Contributing](CONTRIBUTING.md) · [Agent instructions](AGENTS.md)

## Hardware

Checked in the simulator (Simora), not yet on hardware:

- ESP32 (ESP-IDF): ESP32-DevKitC, ESP32-S3-DevKitC-1, ESP32-C3-DevKitM-1, ESP32-C5-DevKitC-1, ESP32-C6-DevKitC-1, Seeed XIAO ESP32S3.
- STM32 (STM32Cube, stand-alone): Nucleo F411RE, F446RE, F767ZI, G071RB, G474RE, C071RB, H743ZI, L432KC, L476RG;
  BlackPill F411CE and F401CC, Blue Pill F103C8.
- Nordic nRF52840 DK; NXP i.MX RT1064 EVK (no `vr::sleep`).
- Started: Nuvoton NuMaker-M032SE and Arduino Zero (Microchip SAM D21): everything but CAN, which they do not have; in the simulator only.

Board data with pins and sources: [`chipdata/boards`](chipdata/boards).

## License

[Apache-2.0](LICENSE). `chipdata/espressif/` contains Espressif esp-gpio-tool data (Apache-2.0), see [NOTICE](NOTICE). Website: [verino.dev](https://verino.dev)
