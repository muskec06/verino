FreeRTOS Kernel V10.3.1, Copyright (C) 2020 Amazon.com, Inc. or its affiliates, MIT License (notice in every file; http://www.FreeRTOS.org).

Taken unchanged (but for line endings) from the STM32CubeH7 package (Middlewares/Third_Party/FreeRTOS/Source); the F1, F4, G0, G4 and L4 packages carry the same
files. The `.c` files are named `.c.inc` so that no build system compiles them by itself: src/backends/freertos_*.c include them when the
project uses verino_rtos.h; `port_<core>.c.inc` and `portmacro_<core>.h` are portable/GCC/ARM_CM*/port.c and portmacro.h. Left out: heap_*.c, timers.c, croutine.c, the MPU parts and all other ports.
`FreeRTOSConfig.h` and `portmacro.h` in this directory are Verino's.
