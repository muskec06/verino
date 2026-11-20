# Phase B — Hardware features and wider reach

<!-- Source: design document v0.4, sections "Hardware features" and "Phase B scope" (19 Nov 2026).
     Opened 2026-11-19 with A-12 (hardware check) deferred by the maintainer; its kit is ready
     (docs/hw-check.md). Each task: Core API + every backend + native simulation + host tests + an
     example that builds for BlackPill, Nucleo-F411RE and ESP32. -->

## Tasks

- [x] **B-01 `vr::AnalogIn`.** `read_raw()` (12 bit everywhere), calibrated `read_mv()`: ESP32 `esp_adc`
  one-shot + eFuse calibration (curve or line fitting, 12 dB), STM32 ADC1 against the factory VREFINT reading;
  ADC inputs generated from stm32-data into the pin table; native `analog_set_mv` / `analog_unavailable`;
  `examples/analog`. CubeMX mode refuses at `begin()` until B-02.
  - Done 2026-11-19: 3 host tests; example 8 880 B (BlackPill), 8 844 B (Nucleo), 143 371 B (ESP32).
- [x] **B-02 CubeMX ADC handles.** `tools/ioc.py` exports ADC handles and channel ranks; `AnalogIn` in CubeMX mode
  converts on the CubeMX handle without reconfiguring it.
  - Done 2026-11-19: ADC pins (`ADC1_IN5`, `ADC_IN5`, `ADCx_IN5`) into `pins.h` and a pin/channel table;
    ADCs in continuous, scan or DMA mode stay with user code (`VR_IOC_ADC_FREE_MASK`, report line). Backend:
    family macros for rank, longest sampling time, L4/G4 single-ended, one calibration per ADC (L4, G0, F1),
    G0 channel removed after the read; `read_mv()` from the factory VREFINT of the family's LL header (F1:
    typical 1.21 V). Builds on F4 (also FreeRTOS), G0, L4, L1.
- [x] **B-03 `vr::Pwm`.** `set_duty_permille`, frequency per timer; STM32 timer channels generated from stm32-data;
  ESP32 LEDC; the pin solver groups channels that share a timer.
  - Done 2026-11-19: timer channels (CH1..4) and each timer's APB bus generated from stm32-data; STM32 picks
    TIM2..5, then TIM9..11, TIM1 last, and moves to another timer the pin connects to when the first runs at
    another frequency; prescaler/period from the measured timer clock. ESP32 LEDC low-speed, timers shared by
    frequency, resolution up to 14 bit. Native: 8 timers x 4 channels, `pwm_duty_permille` / `pwm_hz`;
    4 host tests. `examples/analog`: pot -> LED (1 kHz) + servo (50 Hz). The pin-solver grouping moves to
    B-07 with the capability table; CubeMX mode refuses until B-10.
- [x] **B-04 `vr::Counter` / `vr::Encoder`.** 32-bit with overflow handled inside; ESP32 PCNT (not on C3), STM32
  timer encoder mode.
  - Done 2026-11-20: STM32 Counter in external clock mode 1 on channel 1 or 2 (TIM2, 5, 3, 4, 1, 9; both edges
    only on channel 1, TI1F_ED), Encoder in TI12 mode (A = CH1, B = CH2 of TIM2, 5, 3, 4, 1); pull-up and input
    filter; a timer counts or runs PWM, never both. TIM2/TIM5 are 32 bit; on 16-bit timers the value is widened
    on each read (Counter: read within 65 535 counts, Encoder within 32 767). ESP32 PCNT units with
    `accum_count`, limits +-30 000, 1 us glitch filter; chips without PCNT refuse at `begin()`. Native:
    `pulses()` / `quadrature()`, edges counted with interrupts off; 6 host tests. `examples/knob`: encoder ->
    LED brightness, pulse count per second; 11 052 B (BlackPill), 11 016 B (Nucleo), 147 571 B (ESP32).
    CubeMX mode refuses until B-10.
- [x] **B-05 `vr::Timer`.** Periodic callback in interrupt context; ESP32 gptimer, STM32 basic timers.
  - Done 2026-11-20: `vr::Timer{vr::hz(n), cb, ctx}`, 1 Hz .. 100 kHz, `stop()` / `start()`. ESP32 gptimer at
    1 MHz with auto-reload alarm. STM32 F411 has no basic timers (TIM6/7): the update interrupt of a free
    general timer, TIM9..11 first, TIM5..2 last, handled in registers (HAL_TIM_PeriodElapsedCallback stays free).
    Native: timers run at their own times while the clock moves (64-bit time base, no drift at odd
    frequencies), periods missed under `NoIrq` run once afterwards; `native::advance_us`; 7 host tests.
    `examples/timer`: 2 Hz blink + 1 kHz tick count against `millis()`; 8 392 B (BlackPill), 143 131 B (ESP32).
  - Size check of B-01..B-05 on a program that uses none of them (weather, BlackPill): +464 B over
    pre-phase-B, fixed to +88 B. The pin table is split into bus, ADC and timer tables (+250 B before); timer
    interrupt handlers only call through a pointer set by `Timer::begin()` (timer state, 1 KB RAM, is no longer
    linked); a shared `""` literal kept the Counter messages linked. The 88 B left are the seven handler stubs.
- [x] **B-06 `vr::AnalogOut`.** ESP32/S2 DAC, compile-time error elsewhere (F411, S3, C3, C6).
  - Done 2026-11-20: `write_raw()` (8 bit) and `write_mv()` (nearest step of 3300 / 255 mV, not calibrated),
    callable from a `vr::Timer` callback. ESP32 `dac_oneshot` on GPIO25/26, ESP32-S2 on GPIO17/18.
    `VR_HAS_DAC` comes from `SOC_DAC_SUPPORTED`; without a DAC the constructor is a template whose
    `static_assert` fires only when an `AnalogOut` is created, so other programs build unchanged. Checked:
    `tests/families` env `f411_no_dac` must fail with that message (`expect_fail.sh`), ESP32-S3 fails the same
    way. STM32 lines with a DAC (G0, L4, F446) are CubeMX-mode only and keep the error until their DAC handle
    is used (with B-10). Native: two channels on pins 25/26, `dac_raw` / `dac_mv`; 3 host tests.
    `examples/dac`: 1 Hz sine from a 64 Hz Timer + 0..3.3 V ramp; 141 611 B (ESP32), 140 572 B (ESP32-S2).
    ESP32 weather unchanged at 157 555 B.
- [x] **B-07 Capability table.** `chipdata/` per chip from ESP-IDF `soc_caps.h` and stm32-data; the pin solver uses it
  (ADC2 + Wi-Fi warning, shared timers).
  - Done 2026-11-20: `tools/update_caps.py` writes `chipdata/caps/<chip>.json` (8 ESP32 chips from ESP-IDF 6.1.0
    `soc_caps.h` + the PCNT / gptimer counts from the HAL headers, which left `soc_caps.h` in IDF 6; STM32F411CE/RE
    from stm32-data timer blocks), one schema, `--check` mode. ESP32 solver: roles `pwm` (`hz:`), `dac`, `counter`,
    `encoder_a` / `encoder_b`; limits from the table (LEDC channels, one LEDC timer per distinct frequency, PCNT
    units, DAC pins, no Wi-Fi on H2/P4); `pins.h` notes each pwm pin's LEDC timer; the ADC / Wi-Fi rule reads the
    table. `tests/test_caps.py`: the backends' chip facts (32-bit TIM2/5, the four STM32 timer orders, interrupt
    handlers, ESP32 PCNT / gptimer slot arrays, the DAC message) must match the tables; caught on purpose-made
    mistakes. STM32 has no pin solver yet (pins come from `.ioc` or hand-written `pins.h`): its shared-timer
    choice stays in the backend at run time until the pinpicker task.
- [x] **B-08 DMA in Core.** STM32 DMA stream table from stm32-data; large SPI transfers; `vr::AnalogStream`; UART DMA +
  idle detection. Three steps:
  - [x] B-08a (2026-11-20): DMA routes generated from stm32-data (`kDmaI2c/Spi/Uart/Adc`, one table per kind);
    streams taken per peripheral and direction on first use, least-shared free candidate first. SPI transfers of
    32+ bytes by DMA, polled (no DMA interrupt), split at 65 535; both streams always run (writes discard input,
    reads send 0xFF). Short transfers, or no free stream: a register loop that replaces HAL_SPI_Transmit /
    Receive / TransmitReceive. Net size: `examples/buses` 10 828 -> 9 988 B, families app 20 948 -> 20 100 B;
    programs without SPI unchanged. ESP32 SPI already uses DMA (`SPI_DMA_CH_AUTO`). Checked against RM0383 and
    by a table test; not run on silicon or in an emulator yet (`docs/hw-check.md`). CubeMX mode keeps the HAL
    calls on the CubeMX handle.
  - [x] B-08b (2026-11-20): STM32 UART receive by circular DMA: the ring (`VR_UART_RX_BUFFER`, default 256 B,
    was 128) is filled with no interrupt at all; `available()` / `read()` take the write position from the
    stream counter. With no free stream, the RXNE interrupt fills it as before. A table test checks that the
    three USART receivers still find streams after SPI1..3 took theirs. Idle-line detection is left out: the
    polled API can always see the write position, so it adds nothing yet; it comes with the first frame-based
    driver (Modbus RTU) as `Uart::read_frame()`. Cost for a program with UART receive: about 0.4 KB.
  - [x] B-08c (2026-11-20): `vr::AnalogStream{pin, hz}`: `available()`, `read()` (oldest first, never waits),
    `to_mv()`; ring `VR_ANALOG_STREAM_SAMPLES` (256); one stream, which owns the ADC while it runs (AnalogIn reads
    on it fail). STM32: TRGO of TIM3 / TIM2 triggers ADC1, circular 16-bit DMA, no interrupt, longest sampling time
    that fits 80 % of the period, VREFINT measured at `begin()`; 1 Hz .. 1 MHz. ESP32: `adc_continuous` on ADC1 at
    the chip's rates (ESP32 20 kHz .. 2 MHz), eFuse calibration for `to_mv()`. Native: samples at their own times
    on the simulated clock, `analog_set_wave()`; 5 host tests. `examples/stream`: 20 kHz, per-second count and
    min / max / mean; 10 576 B (BlackPill), 150 287 B (ESP32). Cost when unused: +16 .. 72 B. Not run on silicon.
- [x] **B-10 CubeMX timers.** `tools/ioc.py` exports TIM handles and PWM channels; `Pwm` in CubeMX mode only
  changes the duty of a channel CubeMX configured.
  - Done 2026-11-20: `ioc.py` finds timer pins (`S_TIMx_CHy`) set to PWM Generation or Encoder Interface (others,
    such as input capture, stay with user code) and writes `vr_ioc_tim`, `vr_ioc_tim_clock` (timer clock from the
    .ioc's `RCC.APBxTimFreq_Value`, APB2 for TIM1/8/9/10/11/15/16/17/20 on two-APB parts) and `vr_ioc_tim_pins`;
    labelled pins appear in `pins.h` as `(vr::Pwm)` / `(vr::Encoder)`. `Pwm` starts the channel, sets the duty
    from ARR and reports CubeMX's frequency in `hz()` (one info line when the requested one differs). `Encoder`
    starts encoder mode, needs A on CH1 and B on CH2 and the full counter period (it explains the CubeMX setting
    otherwise), widens 16-bit counters. `Counter`, `Timer`, `AnalogStream` and DAC stay refused in CubeMX mode:
    they would configure a timer or DMA, which is CubeMX's job there. Fixture: TIM2 CH3 PWM (DIM) and TIM3
    encoder (ENC_A / ENC_B) in `tests/cubemx_f411`; families fixture with timer tables for G0 / L4 / L1 / F411.
    The L1 LL ADC header warning (`-Wunused-parameter`, vendor code) is silenced around its include.
- [x] **B-09 Arduino compatibility layer.** `verino/arduino_compat.h`; Adafruit BME280 unchanged as the first proof.
  - Done 2026-11-20: `src/arduino/` (`Arduino.h`, `Print.h`, `Wire.h`, `SPI.h`) + `src/arduino_compat.cpp`, on with
    `custom_verino_arduino = yes` (include path, `ARDUINO=10819`, `VR_ARDUINO_COMPAT`; otherwise nothing is
    compiled). `VR_ARDUINO_WIRE(i2c)` / `VR_ARDUINO_SPI(spi)` bind the buses; Wire holds an
    `endTransmission(false)` write for the next `requestFrom` (one write-then-read); SPI leaves CS to the library
    (Core: `Spi::transfer` with `kNoPin` does not touch CS) and does LSBFIRST in software; Serial writes to the log
    console; pins through a pool of `vr::Pin` (new `Pin::set_mode`); STM32 port registers for BusIO's fast-pin
    path. No vtables: Print / Stream dispatch through function pointers (D-012). Proof: Adafruit BME280 2.3.0,
    BusIO 1.17.4, Unified Sensor 1.1.15 unchanged. Native env `native_arduino`: 6 tests, BME280 over Wire against
    the new register-file device (`native::i2c_device`) with the verino-drivers model's calibration and raw
    values (T, P, H within the integer formulas' rounding), BusIO SPI with CS by digitalWrite against a replay
    script, Serial formatting. `examples/arduino_bme280`: 20 472 B (BlackPill), 175 603 B (ESP32). Programs
    without the layer: unchanged (weather 14 444 B); SPI users +52 B for the CS check.

- [x] **B-11 pinpicker** (found missing in the phase B review; design scope 4). `tools/pinpicker.py` + one HTML
  page, standard library only, 127.0.0.1: GPIOs coloured by capability (strapping, input only, ADC1 / ADC2 with
  Wi-Fi, DAC, reserved), the brief's pins on the left, click to lock a pin; every change runs `pins.solve` with
  the locks as `gpio:` (the page has no rules of its own); Save writes `gpio:` into `verino.yaml` (flow-style
  entries edited in place, comments kept) and the next build regenerates `pins.h`. `pio run -t pinpicker`.
  5 tests incl. an HTTP round trip. With it: the design's 40 MHz SPI rule in the solver (IO_MUX pins above).
- [ ] **B-12 harvest at `hardware` level** (design scope 4: 10+ drivers). Blocked on A-12; 21 drivers at `build`.
- [x] **Renode run (2026-11-20, maintainer's go-ahead).** `tests/renode`: firmware + script for Renode 1.15.3's
  STM32F4 model with an SPI loopback on SPI2; CI job `renode`. 8/8: SPI register loop at 8, 31, 32, 300 and
  70 000 bytes (in place) and write-then-read, UART receive line through the RXNE ring, Timer interrupt at a
  steady rate. Renode 1.15.3 does not model SPI TX DMA (`TXDMAEN`), UART DMA (`CR3`) or the F4 ADC, so the
  firmware turns DMA off with the new `VR_SPI_DMA_MIN` / `VR_UART_RX_DMA` switches; the DMA paths stay on the
  hardware list. A newer Renode build was not tried.

## Order of work (from the design document)


Order of work:

1. **Analog and timing in Core.** `vr::AnalogIn` (calibrated `read_mv()`, `read_raw()`), then `vr::Pwm`
   (`set_duty_permille`), `vr::Counter` / `vr::Encoder` (32-bit, overflow handled inside), `vr::Timer`
   (callback in interrupt context), `vr::AnalogOut` (compile-time error on chips without a DAC: F411, ESP32-S3, C3, C6).
   Native backend simulates each (feed millivolts, drive pulses, read duty).
2. **Capability data.** A per-chip capability table in `chipdata/`, generated from ESP-IDF `soc_caps.h` and
   stm32-data (never hand-written). STM32 AF generator adds ADC inputs and timer channels. The pin solver
   resolves shared PWM timers and warns about ESP32 ADC2 pins when Wi-Fi is on. `tools/ioc.py` exports ADC and
   timer handles and channels; in CubeMX mode `Pwm` only changes the duty.
3. **DMA inside Core.** STM32 DMA stream table generated from stm32-data; DMA for large SPI transfers;
   `vr::AnalogStream` (ESP32 `adc_continuous`, STM32 timer-triggered circular DMA); UART DMA + idle detection
   for high baud rates.
4. **Reach.** pinpicker web tool, full Arduino compatibility layer (`verino/arduino_compat.h`: `TwoWire`,
   `SPIClass`, `Serial`, `millis`/`delay`; first proof: Adafruit BME280 unchanged, compared with the native driver
   on flash and against the same model, moved here from A-09 by change note 0006), harvest grows (10+ drivers at
   `hardware` level).

Stays in the SDK (examples in the skill, not Core): MCPWM, I2S, TWAI/CAN, touch, ULP, ETM, LCD_CAM, USB.
WS2812-type LED strips are a platform-specific driver (RMT / timer + DMA).

Facts this plan rests on (measured, 19 Nov 2026): DAC only on ESP32 and S2 among ESP targets and not on F411;
PCNT absent on ESP32-C3; MCPWM absent on S2 and C3; ESP32 Wi-Fi locks ADC2 (`adc2_wifi_acquire`); continuous
(DMA) ADC only on ADC1 for ESP32 and S3.
