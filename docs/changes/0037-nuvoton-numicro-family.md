# 0037: Nuvoton NuMicro M031/M032 as a stand-alone family

- **Status:** proposed
- **Date:** 2026-12-29
- **Design version:** 0.4
- **Phase / task:** Phase C, asked by the owner
- **Affects:** design document → the list of supported families; no decision in `docs/design/decisions.yaml` is changed

## What the design says

Verino supports ESP32 (ESP-IDF) and STM32 (STM32Cube). 0010 and 0022 proposed i.MX RT and nRF52840.

## What we need instead

A fifth family: Nuvoton's M031 and M032 (Cortex-M0, 48 MHz), starting with the NuMaker-M032SE. Backend `src/backends/numicro.cpp` on the registers. First
slice: clock, `millis`/`micros`, delays, logging, `Pin` with interrupts, `Uart`, `Timer`. Second slice: `I2c`, `Spi` and `vr::net` on a W5500.
Third slice: `AnalogIn`, `AnalogStream`, `Pwm`, `Counter`, `Encoder`. Fourth slice: `Settings`, watchdog, sleep, FreeRTOS.

## Why

The owner wants low-cost parts that a local distributor stocks; Simora runs firmware for the series.

## Impact

- PlatformIO has no platform for Nuvoton. Ours is in `tools/platformio/numicro` (Apache-2.0; the owner's Simora has the same): toolchain, link, boards; no upload yet.
  A project names its folder (`platform = symlink://...`). Without a `framework` line `tools/verino_pre.py` takes Nuvoton's headers, startup file and linker
  script from `chipdata/nuvoton/` (Apache-2.0, by commit); with `framework = stddriver` it builds Nuvoton's own library instead, without Verino.
- The clock is the internal 48 MHz oscillator, no crystal. Its tolerance (data sheet) is that of the baud rates and of `millis()`.
- The pins have no pull resistors to switch on. `InputPullup` is the quasi-bidirectional mode with its weak pull-up; `InputPulldown` returns `Err::Invalid` with a
  log line; `OpenDrain` needs a resistor on the board.
- The chip resets its output latches to 1. `Pin::begin()` makes a new output low, as on the other chips.
- The Cortex-M0 has no divide instruction and no FPU: `micros()` multiplies instead of dividing; `%f` in a log line brings the software floating point with it.
- `Uart` keeps its receive rings (256 bytes for each UART of the part) only in programs that open one.
- `vr::Timer`: four, 1 Hz to 100 kHz. Pin interrupts: eight pins at a time.
- `I2c` on I2C0 and I2C1, polled. SCL = 48 MHz / (4 x (n + 1)), never faster than asked: 400 kHz and 100 kHz are exact, 1 MHz is the limit. A part may hold the clock
  for 25 ms. A stuck bus is freed and the transfer repeated as in 0031.
- `Spi` on SPI0, polled through the FIFO, 48 MHz / (n + 1), at most the data sheet's 24 MHz. QSPI0 (the M031 with 256 KB and more) and the USCI units are not used.
- `AnalogIn` on PB0..PB15, 12 bit, calibrated once at the start, 3.7 us for a conversion; millivolts against an AVDD of 3.3 V, which is assumed.
- `AnalogStream` up to 1 MHz: a timer starts the conversions, PDMA channel 0 fills the ring with a descriptor that names itself as the next one. It takes one of the
  four timers.
- `Pwm` on PWM0 and PWM1: six counters, each with two pins of one frequency, 1 Hz to 480 kHz. BPWM0 and BPWM1 (the M031 with 256 KB and more) are not used.
- `Counter` and `Encoder` count pin interrupts, as on the i.MX RT and the ESP32-C3: a pulse train faster than the interrupts loses counts. The timers can count only on their own pins.
- `Settings`: the store of the other flash chips (`stm32_settings.ipp`) in the last 32 pages, 2 x 8 KB. While a page is erased (20 ms) or a word written
  (60 us) a loop in RAM waits with interrupts off and counts the ticks, so `millis()` stays right; a UART holds 16 bytes meanwhile and loses more.
- `watchdog` on the 38.4 kHz oscillator, which is off by up to 15 % over temperature and supply. The unit has nine intervals only, each four times the one before: Verino takes the
  first that is surely not shorter than asked (1000 ms gives 1.7 s), 23 s at most.
- `sleep::light` and `deep` are both Power-down mode, the lowest of the chip; `deep` restarts it afterwards. The time comes from a timer on the 38.4 kHz
  oscillator, which is measured against the 48 MHz one once a minute; the first sleep keeps one of the four timers. No wake-up by UART.
- FreeRTOS with the kernel's Cortex-M0 port, as on the STM32G0. With its 4 KB for the app's stack the `rtos` example takes 9.4 of the chip's 16 KB RAM.
- Pin solver `tools/pins_numicro.py`: what a pin can carry comes from the same `sys.h` as the backend's table. It keeps ADC pins, the only SPI0 pins and the I2C0
  pair for what needs them, and refuses what the backend would (eight interrupts, two frequencies on one PWM counter).
- Drivers: every driver of `verino-drivers` but `ws2812` (it sends with the ESP32's RMT) has passed a Simora scenario and its failing twin on the NuMaker-M032SE, unchanged; 35 of them
  together take 35 KB of flash and 3 KB of RAM. `numicro` is in their `platforms`.
- No CAN on these chips: `verino_can.h` stops the build with a message. BLE and ESP-NOW are Espressif's only, as before.
- Checked in Simora only (`timer`, `button`, `gps`, `weather`, `buses`, `net_http`, `analog`, `stream`, `knob`, `settings`, `watchdog`, `sleep`, `rtos`, each with a twin that must fail), not on a board.

## Questions for the design session

- The manual does not give the duty of SCL. With equal halves the low time at 400 kHz is 1.25 us, and the data sheet asks for 1.3 us: to be measured on a board.
- Is `tools/platformio/` the right place for a platform of our own, and how does a user's project get it?
