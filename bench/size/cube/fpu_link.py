# Hard-float ABI for the Cortex-M4F and the C++ flags of the other flavours; float printf only
# where the program prints floats (the app), so the blink baseline stays a blink.
Import("env")  # noqa: F821
fpu = ["-mfloat-abi=hard", "-mfpu=fpv4-sp-d16"]
env.Append(CCFLAGS=fpu, LINKFLAGS=fpu,  # noqa: F821
           CXXFLAGS=["-std=gnu++17", "-fno-exceptions", "-fno-rtti",
                     "-fno-threadsafe-statics", "-fno-use-cxa-atexit"])
if env["PIOENV"].endswith("_app"):  # noqa: F821
    env.Append(LINKFLAGS=["-u", "_printf_float"])  # noqa: F821
