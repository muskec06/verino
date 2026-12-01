# 0018: External RAM (PSRAM) through VR_EXT_RAM and the pin tool

- **Status:** applied-pending-review
- **Date:** 2026-12-01
- **Design version:** 0.4
- **Phase / task:** Phase C / follow-up to the PSRAM examples
- **Affects:** decision D-012 (Core C++ policy: no heap) in `docs/design/decisions.yaml`; the pin tool and the
  board data (`chipdata/boards/`); the verino skill

## What the design says

Core has no heap; pin, memory and compatibility rules live in tools and data, not in skill prose; examples
and user code have no `#if` for the chip. The design has nothing on external RAM.

## What we need instead

- Board data may carry `psram: {mb, mode: quad|octal}` with its source (ESP32-S3-WROOM-1 N8R8 and N8R2:
  datasheet Table 1-1 Series Comparison).
- A brief with `ext_ram: true` gets `constexpr size_t EXT_RAM_BYTES` in `pins.h` (0 without PSRAM), and
  `tools/pins.py solve --sdkconfig <file>` (passed by `verino_pre.py`) stops the build when the ESP-IDF
  configuration does not fit the board: PSRAM left off, octal mode missing or set on a quad part,
  `CONFIG_SPIRAM` on a board without the chip.
- `pins.py sim-board` writes `psram_mb` / `psram_octal` into Simora's board file and the machine from the
  chip (`esp32`, `esp32s3`, `esp32c3`; it was `esp32` only); an empty part list is `parts: []`.
- Core (`verino.h`, header only): `VR_EXT_RAM` places a static buffer in PSRAM (ESP-IDF's
  `EXT_RAM_BSS_ATTR` when `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY`), otherwise it is an ordinary static;
  `vr::in_ext_ram(p)` says where a buffer landed.

## Why

Large buffers (sample history, frame buffers, logs) are what PSRAM is bought for. ESP-IDF's usual way is the
heap (`heap_caps_malloc`), which Core does not use; a static buffer in external RAM keeps the no-heap rule
and lets the linker account for it. The size comes from the board data through the tool, so one app runs on
an S3 with PSRAM (1 MB ring) and a C3 without (16 KB ring) with no `#if`: `examples/ext_ram`. The direct
ESP-IDF way stays shown in `examples/psram`.

## Impact

- New: `examples/ext_ram` (S3 N8R8, S3 N8R2, C3; Simora scenarios with twins), `tests/test_examples_ext_ram.py`,
  tests in `tests/test_pins.py`.
- `pins.h` and `sim/board.yaml` of existing briefs are unchanged unless the brief sets `ext_ram`.
- Not breaking. STM32 boards have no `psram` data; `VR_EXT_RAM` is empty there (FMC SDRAM would be a later
  board fact and linker section).

## Questions for the design session

- Should the classic ESP32 (WROVER modules) get board files with `psram` too? They need a sourced module
  table first.
