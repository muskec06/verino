# 0008: `vr::delay_ms` waits at least the time asked; 1 ms FreeRTOS tick on ESP32

- **Status:** applied-pending-review
- **Date:** 2026-11-20
- **Design version:** 0.4
- **Phase / task:** Phase C / C-13
- **Affects:** design document → section "Time"; template `sdkconfig.defaults`

## What the design says

`vr::delay_ms(ms)` blocks for `ms` milliseconds; under FreeRTOS it lets other tasks run.

## What we need instead

`delay_ms(ms)` waits **at least** `ms`, at most about one tick more; `delay_ms(0)` only yields. ESP32 projects
use a 1 ms FreeRTOS tick (`CONFIG_FREERTOS_HZ=1000`, as Arduino-ESP32 does), so the overshoot is under 1 ms.

## Why

The ESP-IDF backend called `vTaskDelay(pdMS_TO_TICKS(ms))` (at least one tick). ESP-IDF's default tick is
100 Hz, `pdMS_TO_TICKS` rounds down, and `vTaskDelay(n)` ends at the n-th tick interrupt, the first of which can
come at once. Measured in QEMU (Simora, `-icount`), 40 calls each, starting at different points between ticks:

| asked | before (100 Hz) | after (100 Hz) | after (1000 Hz) |
| --- | --- | --- | --- |
| 1 ms | 1.0 .. 18.8 ms | 1.5 .. 10.0 ms | 1.2 .. 2.0 ms |
| 8 ms | **0.8** .. 10.5 ms | 8.3 .. 16.6 ms | 8.2 .. 9.0 ms |
| 16 ms | **1.5** .. 17.3 ms | 16.6 .. 24.9 ms | 16.2 .. 17.0 ms |
| 80 ms | **70.8** .. 88.8 ms | 81.5 .. 93.9 ms | 80.2 .. 81.0 ms |

Short waits break drivers that wait for a conversion: aht20 (80 ms), sht3x, sensirion-i2c, ads1115 and mcp4725
wait 1–40 ms with `delay_ms` and could read before the part was done. The STM32 CubeMX + FreeRTOS path had the
same rounding (`pdMS_TO_TICKS`, at least one tick).

## Impact

- `src/backends/espidf.cpp`: sleep whole ticks against an `esp_timer` deadline until it passed.
- `src/backends/stm32cube_ioc.cpp` (FreeRTOS running): the same against `HAL_GetTick()`, + 1 ms like `HAL_Delay`.
- `CONFIG_FREERTOS_HZ=1000` in `template/sdkconfig.defaults` and every ESP32 example (net_http and net_mqtt got a
  `sdkconfig.defaults`). Existing projects keep their tick until their generated `sdkconfig.<env>` is rebuilt;
  `delay_ms` is correct at either rate, only the overshoot differs.
- Cost of the 1 ms tick: 1000 tick interrupts per second instead of 100 (Arduino-ESP32's default for years).
- Not breaking. Native backend unchanged (simulated clock).
