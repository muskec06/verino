# 0021: AnalogStream on i.MX RT with a PIT interrupt per sample instead of DMA

- **Status:** applied-pending-review
- **Date:** 2026-12-03
- **Design version:** 0.4
- **Phase / task:** Phase C / C-65 (i.MX RT1064, `stream` example)
- **Affects:** design document → `vr::AnalogStream`; decision D-043 in `docs/design/decisions.yaml`; the
  AnalogStream comment in `src/verino.h`

## What the design says

D-043: "vr::AnalogStream: one continuous stream into a ring by DMA, read without waiting, oldest lost when late;
it owns the ADC while it runs; STM32 timer TRGO triggers ADC1 with circular 16-bit DMA and no interrupt, ESP32
adc_continuous on ADC1". `verino.h`: "moved into a ring by DMA: no CPU work per sample".

## What we need instead

On the i.MX RT (`mcuxpresso` backend) the stream takes one sample per interrupt: PIT channel 0 interrupts at the
stream rate; its handler reads the conversion it started on the previous tick (ADC HS.COCO0, R0) into the ring
and starts the next one (HC0), so it never waits for the ADC. Everything else stays as D-043: one stream at a
time, it owns its ADC unit's HC0, `read()` never waits, the oldest samples are lost when read too late, same
ring size `VR_ANALOG_STREAM_SAMPLES`. Rate 1 Hz .. VR_MCUX_PIT_HZ / 100 (240 kHz at the assumed 24 MHz PERCLK).

D-043 would then read, for example: "... STM32 timer TRGO triggers ADC1 with circular 16-bit DMA and no
interrupt, ESP32 adc_continuous on ADC1, i.MX RT a PIT interrupt per sample (ADC_ETC/eDMA not used yet)".

## Why

- The hardware-triggered path on the RT (PIT or a timer through XBAR into ADC_ETC, results by eDMA) cannot be
  tested here: Renode 1.17's RT1064 platform has ADC_ETC, XBAR1..3, eDMA and DMA_CH_MUX only as address tags,
  and the PIT only as a tag too. Simora now models the PIT (`ImxrtPit.cs`), the smallest piece that makes a
  timed stream possible; ADC_ETC + XBAR + eDMA would be three new models with no board to check them against.
- Cost of the interrupt: one short handler per sample. At 20 kHz on a 600 MHz Cortex-M7 that is a few percent
  of the core (estimate, not measured on a board).
- Measured in Simora (Renode, MIMXRT1064-EVK, `examples/stream`): `20000 samples/s, 1650 .. 1650 mV` at 1.65 V
  and `20000 samples/s, 2500 .. 2500 mV, mean 2500 mV` at 2.5 V (formula: raw = V / 3.3 x 4095, mV = raw x
  3300 / 4095); the twin (`scenario-mimxrt1064-fail.yaml`, a mean of 30xx mV) fails at step 4. Flash 4912 B.

## Impact

- Code: `src/backends/mcuxpresso.cpp` (AnalogStream on PIT channel 0, `PIT_IRQHandler`, `adc_open()` shared with
  AnalogIn); `examples/stream` gains the `mimxrt1064_evk` env, `boards/mimxrt1064_evk/pins.h` (GPIO1_IO27, the
  same pad as `examples/analog`'s POT) and two scenarios. Simora: `engines/ImxrtPit.cs`, board key `pit_hz`.
- Not breaking: the API is unchanged; STM32 and ESP32 keep DMA.
- Unverified on a board: the PIT clock (PERCLK assumed `VR_MCUX_PIT_HZ` = 24 MHz, no clock tree set up yet) and
  its clock gate CCGR1 CG6 (from the SDK's `fsl_clock.h`, kCLOCK_Pit). Part of C-65 step 7.
- The `verino.h` comment ("by DMA: no CPU work per sample") is wrong for the RT until the design is updated.

## Questions for the design session

- Accept a CPU-driven stream on families without a modelled trigger/DMA path, or require ADC_ETC + eDMA on the
  RT before the stream counts as supported there?
