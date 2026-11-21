# FatFs R0.16 (ChaN)

`ff.c.inc`, `ff.h` and `diskio.h` are FatFs R0.16 as ESP-IDF 6.1 ships it (`components/fatfs/src`: upstream plus
Espressif's optional dynamic buffers, `FF_USE_DYN_BUFFER`, off here). `ff.c` is named `ff.c.inc` so the library
build does not compile it on its own: `src/backends/fatfs.c` includes it on STM32 and native. ESP32 builds use
ESP-IDF's own FatFs component instead. `ffconf.h` is Verino's (see its first comment).

Licence: the FatFs licence (1-clause BSD style), in the header of `ff.c.inc` and `ff.h`: redistributions of
source code must retain the copyright notice, the condition and the disclaimer.
