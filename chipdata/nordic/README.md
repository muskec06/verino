# chipdata/nordic

SoC files of the Nordic nRF52 family, copied unchanged but for line ends (change note 0022). They stand in for a PlatformIO framework:
PlatformIO's `nordicnrf52` platform offers Arduino, Mbed and Zephyr, and the MDK inside its Arduino package lacks a header.

| Path | Origin | Licence |
|---|---|---|
| `nrf52840/include/nrf*.h`, `system_nrf*.h`, `compiler_abstraction.h`, `nrf52840/src/*`, `nrf52840/gcc/*` | `mdk/` of [NordicSemiconductor/nrfx](https://github.com/NordicSemiconductor/nrfx) v2.11.0 | BSD-3-Clause (`nrf52840/LICENSE`); the startup file and the `system_nrf*` files derived from Arm's are Apache-2.0 (SPDX line in each file) |
| `nrf52840/include/core_cm4.h`, `cmsis_*.h`, `mpu_armv7.h` | Arm CMSIS 5 Core, as shipped in PlatformIO's `framework-stm32cubel4` | Apache-2.0 |

No nrfx driver is copied: Verino's backend (`src/backends/nrf52.cpp`) writes the registers through the device header.
