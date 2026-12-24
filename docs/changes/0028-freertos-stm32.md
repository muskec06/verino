# 0028: FreeRTOS on stand-alone STM32, nRF52840 and i.MX RT

- **Status:** applied-pending-review
- **Date:** 2026-12-24
- **Design version:** 0.4
- **Phase / task:** Simora 14/01 and 14/02 (every feature on every board)
- **Affects:** `verino_rtos.h` (C-14), tools/verino_pre.py, NOTICE

## What the design says

`verino_rtos.h` runs on ESP-IDF and on STM32 projects whose .ioc enables FreeRTOS; a stand-alone STM32, the nRF52840 and the i.MX RT1064 have no RTOS.

## What we need instead

The same source file builds for those boards. src/third_party/freertos holds the FreeRTOS kernel V10.3.1 (MIT) as ST's Cube
packages carry it, with the ports for Cortex-M0(+), M3, M4F and M7. The pre-script looks for `#include <verino_rtos.h>` in the project's
src/ and include/ and writes `VR_RTOS_KERNEL` into a generated header; `custom_verino_rtos = yes | no` overrides it. Then

- the app runs in a task (`VR_APP_STACK` bytes, 4096 by default; priority 1 as on ESP32), and the objects at file scope begin there;
- millis() and the kernel share one 1 kHz tick (SysTick; TIMER4 on the nRF52840, whose SysTick stops in WFI); `delay_ms` lets other tasks run; the idle task waits in WFI;
- I2C, SPI, the ADC and the log have mutexes with a 50 ms (log 100 ms) limit; a UART still belongs to one task;
- interrupts that may call the kernel start at priority 5 (STM32), 2 (i.MX RT) and 1 (nRF52840); on the i.MX RT the GPIO and vr::Timer
  interrupts ran at the reset value 0, above any limit, and are at 5 now, with or without an RTOS;
- memory is static only (no heap, no `xTaskCreate`); a stack overflow ends in `log::fatal` with the task's name;
- `vr::sleep::light` stops all tasks and moves the kernel's tick on by the time slept (it said Busy in CubeMX mode and still does).

An app without `verino_rtos.h` gets none of this (0 to 8 bytes more flash in the examples).

## Why

14 of Simora's 22 boards had no RTOS, and an app with tasks could not move from an ESP32 to an STM32.

## Impact

About 5 KB of flash and 5.6 KB of RAM, 4 KB of it the app's stack (F103 and G071, app that logs twice a second). examples/rtos has eight STM32 boards with scenarios that pass and
twins that fail, and the nRF52840 and the i.MX RT1064 as well; Simora's rtos-load spike sends 3000 items from a 1 kHz interrupt while two tasks share an SPI bus. Not run on a real board.
Not covered: tickless idle, FreeRTOS software timers.
