# chipdata/nuvoton

Chip files of Nuvoton's NuMicro M031/M032 series, copied unchanged but for line ends (change note 0037). They stand in for a PlatformIO framework.

| Path | Origin | Licence |
|---|---|---|
| `m031/include/*_reg.h`, `M031Series.h`, `NuMicro.h`, `irqn.h`, `system_M031Series.h` | `Library/Device/Nuvoton/M031/Include` of [OpenNuvoton/m031bsp](https://github.com/OpenNuvoton/m031bsp), commit ccc1db4451934a53a210043de1461e5fdaae91af | Apache-2.0 (`m031/LICENSE`, `m031/NOTICE`) |
| `m031/include/{acmp,adc,...,wwdt}.h` | `Library/StdDriver/inc` of the same commit (`M031Series.h` includes them; the pin functions come from `sys.h`) | Apache-2.0 |
| `m031/gcc/startup_M031Series.S`, `gcc_arm_128k.ld` | `Library/Device/Nuvoton/M031/Source/GCC` of the same commit; `tools/verino_pre.py` writes the chip's memory sizes, a section for functions in RAM and one that a restart keeps into a copy of the linker script | Apache-2.0 |
| `m031/include/core_cm0.h`, `cmsis_*.h`, `m-profile/` | Arm CMSIS 6 Core, as shipped in PlatformIO's `framework-cmsis` 2.60300.0 | Apache-2.0 |

No driver source of Nuvoton's StdDriver is copied: Verino's backend (`src/backends/numicro.cpp`) writes the registers through these headers.
`src/backends/numicro_pins.h` is generated from `sys.h` by `tools/update_nuvoton_pins.py`.
