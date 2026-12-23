# 0024: STM32C071 in stand-alone mode (Nucleo-C071RB)

- **Status:** applied-pending-review
- **Date:** 2026-12-23
- **Design version:** 0.4
- **Phase / task:** Simora 6/06b (more STM32 boards)
- **Affects:** design "Chip families" (stand-alone product lines); chipdata/families.json

## What the design says

Stand-alone mode covers the phase A lines (F401, F411, F446, G071, F103, L476, L432) and, by notes 0014 and 0023,
F767 and G474; every other line uses CubeMX mode.

## What we need instead

STM32C071xx joins the stand-alone lines: AF table `stm32_af_c071.h` (stm32-data-generated, same revision) and a 48 MHz
clock tree without a PLL (RM0490: HSI48 undivided or a 48 MHz crystal, 1 flash wait state). The other blocks follow
the G0 paths (`VR_STM32_G0_LIKE`: GPIO, EXTI, ADC, DMAMUX, grouped vectors), with 5 DMA channels, ADC inputs up to 22
and the reset flags in RCC CSR2 (vr::reset_reason). VREFINT_CAL at 0x1FFF756A, 3.0 V (ST's stm32c0xx_ll_adc.h). Board
nucleo_c071rb: console USART2 on PA2/PA3, HSI, header pins from Zephyr; no morpho map (none found to read).

Not covered: vr::sleep (a compile-time error says so; the C0's RTC has no wake-up timer), USB, the smaller C0 lines.

## Why

The C0 is ST's lowest-cost line, the usual step up from an 8-bit part.

## Impact

Measured on Simora/Renode, each with a twin that fails: weather (I2C), buses (SPI flash, UART GPS), analog, stream,
timer, watchdog; Simora's I2C, SPI, settings and PWM spikes. weather takes 18.4 of 128 KB flash. tests/families builds
nucleo_c071rb; G071, G474 and F411 builds keep their size to the byte. Not run on a real board.
