# 0022: Nordic nRF52840 as a stand-alone family

- **Status:** proposed
- **Date:** 2026-12-23
- **Design version:** 0.4
- **Phase / task:** Phase C / C-67
- **Affects:** design document → the list of supported families; no decision in `docs/design/decisions.yaml` is changed

## What the design says

Verino supports ESP32 (ESP-IDF) and STM32 (STM32Cube). Other families are deferred. 0010 proposed i.MX RT as a third.

## What we need instead

A fourth family: Nordic nRF52840 (Cortex-M4F, Bluetooth), starting with the nRF52840 DK. Backend `src/backends/nrf52.cpp`
on the registers, with the units that have DMA (UARTE, TWIM, SPIM). First slice: pins and pin interrupts, `Uart`, `I2c`,
`Spi`, `Timer`, delays, logging, `Settings`, watchdog, sleep; second slice: `AnalogIn`, `Pwm`. Later: BLE, the USB console, `Counter`,
`Encoder`, `AnalogStream`.

## Why

The user wants more microcontrollers; the nRF52840 is the common low-power Bluetooth part and Simora can run its firmware.
PlatformIO's `nordicnrf52` platform offers Arduino, Mbed and Zephyr only, so the device files come from Nordic's nrfx
repository (`mdk/`, BSD-3-Clause and Apache-2.0) and are vendored in `chipdata/nordic/`, as 0010 did for NXP. PlatformIO
builds such a project without a `framework` line; `tools/verino_pre.py` adds startup file, linker script and flags.

## Impact

- `millis()` and `micros()` use TIMER4 (SysTick stops while the CPU sleeps), light sleep RTC2, pin interrupts GPIOTE (8 at most).
- EasyDMA cannot read flash: constant data is copied through a buffer; one I2C write from flash is limited to 256 bytes
  (`VR_NRF_I2C_BOUNCE`). I2C0/SPI0 and I2C1/SPI1 are one unit each: the second `begin()` gets `Err::Busy`.
- `sleep::deep(ms)` with a time idles in System ON and then restarts the chip, since System OFF has no timer; without a time it
  is System OFF. All RAM is retained, `VR_KEEP` works in both.
- `AnalogIn::read_raw()` is a share of VDD (4095 = VDD, as VDDA on STM32); `read_mv()` measures against the internal 0.6 V
  reference, so it does not depend on VDD. The offset is calibrated once per start.
- `Pwm`: four units, four pins each with one frequency, 4 Hz to 160 kHz; any pin. Adding a pin to a running unit costs its
  other pins one period, because the pins may change only while the unit is off.
- `vr::net` runs over a W5500, with the same file as STM32 (`stm32_net.ipp`); the MAC address is a hash of FICR DEVICEID.
- Pin solver: `tools/pins_nrf52.py` with `chipdata/boards/nrf52840_dk.yaml`. Signals above 10 kHz keep off the pins near the
  radio while others are free, else the solver adds a note (Product Specification, pin assignments).
- Baud rates are the 18 that Nordic lists; others return `Err::Invalid`.
- Checked in Simora only (`timer`, `button`, `weather`, `buses`, `analog`, `net_time`, `settings`, `sleep`, `watchdog`, each with a twin that must
  fail). Not on a board: the current in sleep, the address-only I2C write (bus scan), System OFF with a debugger attached.

## Questions for the design session

- Is Zephyr's board file an accepted source for the DK's pins (console, LED1, BUTTON1, Arduino header)? Used so far.
