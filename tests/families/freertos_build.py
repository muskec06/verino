# Build the FreeRTOS kernel from PlatformIO's STM32Cube F4 package for the l4/f411 RTOS check.
Import("env")  # noqa: F821
import os
fw = env.PioPlatform().get_package_dir("framework-stm32cubef4")  # noqa: F821
rtos = os.path.join(fw, "Middlewares", "Third_Party", "FreeRTOS", "Source")
port = os.path.join(rtos, "portable", "GCC", "ARM_CM4F")
env.Append(CPPPATH=[os.path.join(rtos, "include"), port])  # noqa: F821
env.BuildSources("$BUILD_DIR/FreeRTOS", rtos, "-<*> +<tasks.c> +<queue.c> +<list.c>")  # noqa: F821
env.BuildSources("$BUILD_DIR/FreeRTOS/port", port, "+<port.c>")  # noqa: F821
env.BuildSources("$BUILD_DIR/FreeRTOS/heap", os.path.join(rtos, "portable", "MemMang"), "-<*> +<heap_4.c>")  # noqa: F821
