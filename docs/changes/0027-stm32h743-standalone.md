# 0027: STM32H743 in stand-alone mode (Nucleo-H743ZI)

- **Status:** applied-pending-review
- **Date:** 2026-12-24
- **Design version:** 0.4
- **Phase / task:** Simora 13/01 to 13/03 (more STM32 boards)
- **Affects:** design "Chip families" (stand-alone product lines); chipdata/families.json; note 0014, which left the H743 in CubeMX mode

## What the design says

Stand-alone mode covers the phase A lines and, by notes 0014, 0023 and 0024, F767, G474 and C071; the H743 uses CubeMX mode.

## What we need instead

STM32H743xx joins the stand-alone lines: AF table `stm32_af_h743.h` (stm32-data-generated, same revision) and a 400 MHz clock tree
(RM0433: voltage scale 1, PLL1 VCO 800 MHz, P 400 MHz, Q 100 MHz for SPI1 to SPI3 and the FDCAN, AHB 200 MHz, all APBs 100 MHz). 480 MHz
needs scale 0 and revision V, so it is not used. Instruction cache on, data cache off (as on the F7). Blocks of their own: SPI
(TSIZE, CSTART, EOT), DMA streams behind DMAMUX1, ADC1 with 12 bits (VREFINT is read on ADC3), FDCAN1 and 2 with classic frames and
16 frames each way, `vr::Settings` in the last two sectors of 128 KB of bank 2 (units of 32 bytes with ECC), `vr::sleep`, reset flags
in RSR. Board nucleo_h743zi: console USART3 on PD8/PD9, HSI, header pins from Zephyr.

Not covered: Ethernet, USB, the 1 MB parts' flash map (a compile-time error), A2, A4 and A5 of the Nucleo (inputs of ADC3 only).

## Why

The H7 is ST's fastest single-core line and a common choice for motor control, audio and displays.

## Impact

Measured on Simora/Renode, each with a twin that fails: weather, buses, analog, stream, timer, watchdog, can; Simora's I2C, SPI, settings,
sleep, CAN filter, PWM and chip-setup spikes. A torn settings record is copied away at the next start. The settings store writes the
same bytes as before on the other chips. Not run on a real board.
