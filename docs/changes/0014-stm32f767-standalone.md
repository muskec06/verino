# 0014: STM32F767 in stand-alone mode (Nucleo-F767ZI)

- **Status:** applied-pending-review
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Simora S3-04e (STM32 boards; maintainer: "F767/H743 if not hard")
- **Affects:** design "Chip families" (stand-alone product lines); chipdata/families.json

## What the design says

Stand-alone mode covers the phase A lines (F401, F411, F446, G071, F103, L476, L432); every other line uses
CubeMX mode.

## What we need instead

STM32F767xx joins the stand-alone lines: AF table `stm32_af_f767.h` (stm32-data-generated, same revision),
216 MHz clock tree (RM0410: voltage scale 1 with over-drive, 7 flash wait states, APB1 54 MHz, APB2 108 MHz;
HSI or board crystal, VCO 432 MHz), the newer I2C/USART/SPI blocks shared with G0/L4 (`VR_STM32_V2_IP`) and the
F4's DMA streams and ADC, USART1..3, UART4/5, USART6, UART7/8. Instruction cache on, data cache off (DMA buffers
would need cache maintenance). VREFINT_CAL at 0x1FF0F44A (ST's stm32f767xx.h). Board nucleo_f767zi: console
USART3 on PD8/PD9 (the ST-LINK virtual COM port per UM1974, as NuttX's board page quotes it), HSI.

## Why

The maintainer asked for an STM32F7 board; the F7 differs from lines Verino already has only in the clock tree
and its UART set. Renode runs it (its STM32F746 platform with the F767 memory, Simora's F4 DMA model).

## Impact

Measured on Simora/Renode: I2C (SHT3x, AHT20), SPI (MAX31855, MAX6675) and the W5500 MQTT example pass, twins
fail. tests/families builds nucleo_f767zi (23 KB flash). STM32H743 stays in CubeMX mode: a new clock and power
tree, DMAMUX, its own ADC and SPI blocks, and Renode's STM32H7 platform has no RCC model.
