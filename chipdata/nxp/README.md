# chipdata/nxp

SoC files of the NXP i.MX RT family, copied unchanged (change note 0010, plan C-65). They stand in for
a PlatformIO framework: PlatformIO's `nxpimxrt` platform offers only Zephyr and Mbed.

| Path | Origin | Licence |
|---|---|---|
| `mimxrt1064/include/MIMXRT1064*.h`, `fsl_device_registers.h`, `system_MIMXRT1064.h`, `mimxrt1064/gcc/*` | `devices/MIMXRT1064` of [nxp-mcuxpresso/mcux-sdk](https://github.com/nxp-mcuxpresso/mcux-sdk) at commit `8a289764d763ad06e0c3a05c885644ed98b970af` | BSD-3-Clause (component "SDK_Device" in the SDK's `SW-Content-Register.txt`; every file carries an SPDX line) |
| `mimxrt1064/include/core_cm7.h`, `cmsis_*.h`, `m-profile/*` | Arm CMSIS 6 Core, as shipped in PlatformIO's `framework-cmsis` | Apache-2.0 |

The SDK repository as a whole is under the NXP software licence (LA_OPT_NXP_Software_License); only the
components above are used and they are BSD-3-Clause. No SDK driver (`fsl_*.c`) is copied: Verino's backend
writes the registers through the device header.
