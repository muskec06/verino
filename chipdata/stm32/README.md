# STM32 pin data

`src/backends/stm32_af_<family>.h` (the pin → alternate-function table of the stand-alone STM32
backend) is generated from [stm32-data-generated](https://github.com/embassy-rs/stm32-data-generated)
chip files with `tools/update_stm32_af.py`. The revision used is in `UPSTREAM_COMMIT`; the licence
(Apache-2.0 option of the dual licence) is in `LICENSE`. Do not edit the generated header.

Phase A: `f411` from STM32F411CE (BlackPill) and STM32F411RE (Nucleo-F411RE). More families come
with task A-04 (`chipdata/families.json`).
