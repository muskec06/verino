# Change notes

Coding sessions record deviations from the design here (see [`../design-sync.md`](../design-sync.md)). One file per change, from [`TEMPLATE.md`](TEMPLATE.md).

| # | Title | Status | Design version |
| --- | --- | --- | --- |
| [0001](0001-flags-from-project-pre-script.md) | Compiler flags come from a project pre-script | incorporated | 0.4 |
| [0002](0002-native-backend-and-formatter.md) | Native backend scope, formatter extensions, library manifest for native | incorporated | 0.4 |
| [0003](0003-bus-descriptors-spi-uart.md) | Bus descriptors in pins.h, SPI and UART API, STM32 pin data | incorporated | 0.4 |
| [0004](0004-families-and-board-table.md) | Family table drives the build, board table holds clock and console | incorporated | 0.4 |
| [0005](0005-cubemx-mode-ioc-tool.md) | CubeMX mode from a real project: ioc.py, masks, callbacks, time base | incorporated | 0.4 |
| [0006](0006-driver-repository-and-fetch.md) | Driver repository, fetch tool and `drivers:` in verino.yaml | incorporated | 0.4 |
| [0007](0007-espressif32-8-idf-6.md) | ESP32 on espressif32 8.0.0 (ESP-IDF 6.1) | incorporated | 0.4 |
| [0008](0008-delay-ms-at-least.md) | `delay_ms` waits at least the time asked; 1 ms tick on ESP32 | applied-pending-review | 0.4 |
| [0009](0009-simulator-renamed-simora.md) | the simulator repository is renamed from Tezgah to Simora | applied-pending-review | 0.4 |
| [0010](0010-nxp-imxrt-family.md) | NXP i.MX RT1064 as the next stand-alone family | proposed | 0.4 |
| [0011](0011-pin-open-drain.md) | vr::Pin gets an OpenDrain mode | applied-pending-review | 0.4 |
| [0012](0012-espidf-app-core-idle-watchdog.md) | ESP-IDF: the task watchdog stops watching the idle task of the app's core | applied-pending-review | 0.4 |
| [0013](0013-stm32-pin-solver.md) | The pin solver also solves STM32 stand-alone boards | applied-pending-review | 0.4 |
| [0014](0014-stm32f767-standalone.md) | STM32F767 in stand-alone mode (Nucleo-F767ZI) | applied-pending-review | 0.4 |
| [0015](0015-net-tcp-server.md) | vr::net::TcpServer (a server on the device) | applied-pending-review | 0.4 |
| [0016](0016-arduino-sketch-entry-and-analogread.md) | Arduino layer: setup()/loop() sketches and analogRead | applied-pending-review | 0.4 |
| [0017](0017-arduino-virtual-print-and-string.md) | Arduino layer: an overridable Print::write and a fixed-size String | proposed | 0.4 |
| [0018](0018-external-ram-vr-ext-ram.md) | External RAM (PSRAM) through VR_EXT_RAM and the pin tool | applied-pending-review | 0.4 |
| [0019](0019-web-server-and-websocket.md) | Verino web server with WebSocket (verino_web.h) | applied-pending-review | 0.4 |
| [0020](0020-llm-friendly-core-names.md) | Core names and diagnostics for code that LLMs write | applied-pending-review | 0.4 |
| [0021](0021-analogstream-imxrt-pit-interrupt.md) | AnalogStream on i.MX RT with a PIT interrupt per sample instead of DMA | applied-pending-review | 0.4 |
| [0022](0022-nordic-nrf52840-family.md) | Nordic nRF52840 as a stand-alone family | proposed | 0.4 |
| [0023](0023-stm32g474-standalone.md) | STM32G474 in stand-alone mode (Nucleo-G474RE) | applied-pending-review | 0.4 |
| [0024](0024-stm32c071-standalone.md) | STM32C071 in stand-alone mode (Nucleo-C071RB) | applied-pending-review | 0.4 |
| [0025](0025-imxrt-pin-solver.md) | Pin solver, board data and W5500 network for the i.MX RT1064 EVK | applied-pending-review | 0.4 |
| [0026](0026-imxrt-pads.md) | The i.MX RT1064 backend routes its pads | applied-pending-review | 0.4 |
| [0027](0027-stm32h743-standalone.md) | STM32H743 in stand-alone mode (Nucleo-H743ZI) | applied-pending-review | 0.4 |
| [0028](0028-freertos-stm32.md) | FreeRTOS on stand-alone STM32, nRF52840 and i.MX RT | applied-pending-review | 0.4 |
| [0029](0029-counters-esp32c3.md) | vr::Counter and vr::Encoder on the ESP32-C3 | applied-pending-review | 0.4 |
| [0030](0030-w5500-comes-back.md) | A W5500 that lost its cable, wires or power comes back | applied-pending-review | 0.4 |
| [0031](0031-i2c-stuck-bus.md) | vr::I2c frees a stuck bus | applied-pending-review | 0.4 |
| [0032](0032-espressif32-9.md) | ESP32 on espressif32 9.0.0 (ESP-IDF 6.1.1) | applied-pending-review | 0.4 |
| [0033](0033-i2c-limit.md) | a driver limits the speed of its I2C bus | applied-pending-review | 0.4 |
| [0034](0034-esp32-adc-only-when-used.md) | ESP32 family: the ADC driver only in programs that use it | applied-pending-review | 0.4 |
| [0035](0035-clock64-partition.md) | 64-bit clocks and `vr::Partition` | applied-pending-review | 0.4 |
| [0036](0036-platform-versions.md) | Every PlatformIO platform has a version | applied-pending-review | 0.4 |
| [0037](0037-nuvoton-numicro-family.md) | Nuvoton NuMicro M031/M032 as a stand-alone family | proposed | 0.4 |
| [0038](0038-what-a-driver-needs.md) | A driver's manifest says what it needs | proposed | 0.4 |
| [0039](0039-pins-from-drivers.md) | The pin solver reads the drivers | proposed | 0.4 |
| [0040](0040-one-app-every-chip.md) | One app for every chip, held by a check | proposed | 0.4 |
| [0041](0041-one-name-per-driver.md) | A driver is named once, and the pin solver runs on every platform | proposed | 0.4 |
