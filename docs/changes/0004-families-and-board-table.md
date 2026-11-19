# 0004: Family table drives the build, board table holds clock and console

- **Status:** incorporated (design document v0.4 updated 2026-11-19; decision D-026)
- **Date:** 2026-11-19
- **Design version:** 0.4
- **Phase / task:** Phase A / A-04
- **Affects:** design document → "Per-chip-family builds", "STM32 backends"; decisions D-019, new D-026

## What the design says

- One pre-script plus a family table; STM32 GCC 12.3, FPU from the CPU, gnu++17. The stand-alone backend serves
  only phase A boards "with a small default table".

## What we need instead

1. `chipdata/families.json` has `series` (HAL header, I2C peripheral version), `standalone` (product lines with clock
   tree and AF table; phase A: `STM32F411xE`) and `boards` (crystal frequency, console USART).
2. `tools/verino_pre.py` reads it (from the repo or the installed library; an identical fallback copy is checked by
   `tests/test_families.py`) and generates `$BUILD_DIR/verino/vr_hal.h`: series defines, the HAL header, and for
   stand-alone mode the AF header, `VR_HSE_HZ`, `VR_LOG_UART_PORT`. On a line without stand-alone support it writes an
   `#error` that names CubeMX mode (`custom_verino_pins = ioc`). Gating is per product line, not per series:
   STM32F446 is F4 and still stops.
3. The board decides the clock source. Nucleo-F411RE has no 25 MHz crystal (the prototype assumed one for every
   board); boards without a crystal entry use the internal 16 MHz HSI, and a crystal that does not start falls back to HSI.
4. Without the pre-script the library build stops with one line saying how to add it.

## Why / evidence

- `tests/families`: G071, L476 and F446 stand-alone stop with the hint; Nucleo-F411RE builds (13 956 B); the
  CubeMX-mode backend builds on G071 (14 196 B) and L476 (9 456 B). The G0 build found two F4 assumptions in the
  CubeMX backend (SPI3/APB2 clock lookup, EXTI `RTSR` vs `RTSR1`, split EXTI callbacks); fixed.

## Impact

- Not breaking. CI: `families` job (expected failures) and three more build-matrix entries.
