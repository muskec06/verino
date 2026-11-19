# Phase B — Hardware features and wider reach

<!-- Source: design document v0.4, sections "Hardware features" and "Phase B scope" (19 Nov 2026).
     Not started; tasks get IDs and acceptance checks when phase A closes (gate A). -->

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
