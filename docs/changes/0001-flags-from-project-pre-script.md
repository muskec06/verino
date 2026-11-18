# 0001: Compiler flags come from a project pre-script, not from the library extraScript

- **Status:** incorporated (design document v0.4 updated 2026-11-19)
- **Date:** 2026-11-19
- **Design version:** 0.4
- **Phase / task:** Phase A / A-01
- **Affects:** design document → "PlatformIO" → "Verino'yu PlatformIO'ya bağlama yolları" and "Çip ailelerine göre derleme" (says `tools/build.py` via `library.json` → `build.extraScript`); decision D-013, D-019

## What the design says

"Tek bir derleme betiği (`tools/build.py`, `library.json` → `build.extraScript`) ve bir aile tablosu yeterli."

## What we need instead

Two scripts:

- `tools/verino_pre.py` — **project** pre-script (`extra_scripts = pre:tools/verino_pre.py`, copied into every project by the template). Sets FPU, C++ flags and `VR_MODE_IOC`.
- `tools/library_build.py` — library extraScript. Sets no flags; only warns when the pre-script did not run.

## Why

Measured with `pio run -v` on `examples/weather` (BlackPill F411): flags appended from the library extraScript reached the framework objects (`system_stm32f4xx.o` had `-mfloat-abi=hard`) but not the project sources (`app.o` had neither `-mfloat-abi=hard` nor `-std=gnu++17`). Mixed float ABIs do not link. With the project pre-script all objects get the same flags.

## Impact

Template gains `tools/verino_pre.py`; `skills/verino` copies it. No API change. The v0.3 `platformio.ini` snippet in the design already had `extra_scripts = pre:tools/verino_pre.py`, so the design document only needs the "Chip families" paragraph corrected.
