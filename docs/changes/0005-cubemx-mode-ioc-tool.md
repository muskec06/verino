# 0005: CubeMX mode from a real project: ioc.py, masks, callbacks, time base

- **Status:** incorporated (design document v0.4 updated 2026-11-19; decision D-027)
- **Date:** 2026-11-19
- **Design version:** 0.4
- **Phase / task:** Phase A / A-05
- **Affects:** design document → "STM32 CubeMX integration", "Pin configuration"; decision table row "STM32 CubeMX"

## What the design says

- CubeMX mode is the second backend; `tools/ioc.py` writes `pins.h` from GPIO labels, the handle table, and two lines in `main.c`.

## What we learned from a real project

Checked on muskec06/traffic_card (CubeMX 6.3, STM32CubeIDE layout, STM32L152). The repo is GPL-2.0, so it is used
only as a local test target; the committed fixture is a hand-written `.ioc` in the same format.

1. **HAL tick on a timer.** CubeMX moves the HAL time base to TIM6 when the project asks for it; SysTick may then be off
   and the SysTick-based `micros()` divides by zero. The generated header says `VR_IOC_TIMEBASE_SYSTICK 0`; `micros()`
   then counts DWT cycles (Cortex-M3/M4/M7) and carries the remainder; M0 falls back to millisecond resolution.
2. **User code owns callbacks and DMA.** The project receives USART1 with `HAL_UARTEx_ReceiveToIdle_DMA` and its own
   `HAL_UARTEx_RxEventCallback`; USART2/3 have no NVIC interrupt. Verino must not define HAL callbacks unconditionally
   (duplicate symbols) nor start interrupt RX on such ports. The `.ioc` gives the facts: `VR_IOC_UART_RX_MASK`
   (interrupt on, no DMA RX) and `VR_IOC_EXTI_MASK` (labelled EXTI pin, NVIC vector on). Verino defines
   `HAL_UART_RxCpltCallback` / `HAL_GPIO_EXTI_Callback` only when the mask is not zero; `VR_IOC_NO_*_CALLBACK` plus
   `vr_ioc_uart_rx_complete()` / `vr_ioc_exti()` serve projects with their own callbacks. `vr::Uart::begin()` with RX on
   a port outside the mask fails with a log line.
3. **Names.** Buses are `I2C1_BUS`, `USART2_BUS`, `SPI1_BUS` (`I2C1` itself is a CMSIS macro); `I2C_MAIN` / `SPI_MAIN`
   are added when there is exactly one. Labels are sanitised (spaces, leading digit, CMSIS names, duplicates reported).
4. **Building the CubeMX project with PlatformIO.** `ioc.py init` writes `src_dir = Core`,
   `board_build.stm32cube.custom_config_header = yes` and `custom_system_setup = yes` (the project's own
   `stm32xx_hal_conf.h`, `system_stm32xx.c` and startup file), the project's linker script, and copies the pre-script.
   This resolves the system/startup duplication noted in the plan. The HAL itself comes from PlatformIO's package.
5. **Warnings worth showing:** PA13/PA14 used as GPIO (SWD stops working: traffic_card drives PA13 as an output).

## Evidence

- traffic_card + a Verino app: builds, 19 444 B flash. `tests/families` gains `l1_ioc` (L1 bus layout, timer time base).
- `tests/test_ioc.py`: 10 cases; the committed fixture outputs are checked to equal today's generator output.
- The build also flagged a bug in traffic_card itself: `sendStatus()` writes `txBuffer[5]` into a 5-byte buffer.

## Impact

- `pins.h` in CubeMX mode is generated, never hand-written. Not breaking (no users).
