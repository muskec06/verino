# 0023: STM32G474 in stand-alone mode (Nucleo-G474RE)

- **Status:** applied-pending-review
- **Date:** 2026-12-23
- **Design version:** 0.4
- **Phase / task:** Simora 6/06a (more STM32 boards)
- **Affects:** design "Chip families" (stand-alone product lines); chipdata/families.json

## What the design says

Stand-alone mode covers the phase A lines (F401, F411, F446, G071, F103, L476, L432) and, by note 0014, F767;
every other line uses CubeMX mode.

## What we need instead

STM32G474xx joins the stand-alone lines: AF table `stm32_af_g474.h` (stm32-data-generated, same revision) and a
170 MHz clock tree (RM0440: range 1 boost, 4 flash wait states, HSI16 or the board crystal / 4 x 85 / 2, both APBs
at 85 MHz so that SPI still reaches 400 kHz). The other blocks follow the L4 paths (`VR_STM32_L4_LIKE`: GPIO, EXTI,
ADC1, USART1..3, UART4/5, TIM15..17 vectors) and the G0's DMAMUX routing; vr::Settings uses the last 16 KB of
bank 2 (factory option DBANK = 1, 2 KB pages). VREFINT_CAL at 0x1FFF75AA, 3.0 V (ST's stm32g4xx_ll_adc.h). Board
nucleo_g474re: console USART2 on PA2/PA3 (ST-LINK virtual COM port), HSI, header and morpho pins from Zephyr.

Not covered: vr::sleep (a compile-time error says so), vr::Can (the G4 has FDCAN only), I2C4, ADC2..5 (so A2/PA4 has
no vr::AnalogIn), the DACs and the high-resolution timer. On this chip I2C1 has no SCL on PB6: use PB8 or PA15.

## Why

The G4 is the STM32 line for motor and power control and had no board in Verino or Simora.

## Impact

Measured on Simora/Renode, each with a twin that fails: weather (I2C), buses (SPI flash, UART GPS), analog, stream
(ADC1 by TIM3 trigger and circular DMA), timer, watchdog; Simora's settings and PWM spikes. tests/families builds
nucleo_g474re; L476, G071, F411, F103 and F767 builds keep their size to the byte. Not run on a real board.
