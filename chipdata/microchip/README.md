# chipdata/microchip

Chip files of Microchip's SAM D21, copied unchanged but for line ends (change note 0044). They stand in for a PlatformIO framework.

| Path | Origin | Licence |
|---|---|---|
| `samd21/include/samd21g18a.h`, `system_samd21g18a.h`, `component-version.h`, `component/`, `instance/`, `pio/` | `samd21a/include` of [Microchip.SAMD21_DFP 3.9.287](https://packs.download.microchip.com/) (the archive's SHA-256: 53c1ce0627adb112aa7db8acb7158786966b61a24eb4f5184cb49e16af5f98b4) | Apache-2.0 (`samd21/LICENSE`, `samd21/NOTICE`) |
| `samd21/gcc/startup_samd21g18a.c`, `samd21g18a_flash.ld` | `samd21a/gcc/gcc` of the same pack; `tools/verino_pre.py` writes the board's memory and a section that a restart keeps into a copy of the linker script | Apache-2.0 |
| `samd21/include/core_cm0plus.h`, `cmsis_*.h`, `m-profile/` | Arm CMSIS 6 Core, as shipped in PlatformIO's `framework-cmsis` 2.60300.0 | Apache-2.0 |

No driver source of Microchip is copied: Verino's backend (`src/backends/samd21.cpp`) writes the registers through these headers.
`src/backends/samd21_pins.h` is generated from `pio/samd21g18a.h` by `tools/update_samd21_pins.py`.
