# Verino project pre-script: platformio.ini -> extra_scripts = pre:tools/verino_pre.py
# It must run as a *project* pre-script: flags appended from a library extraScript reach the
# framework but not the project sources (measured, change note 0001).
# Applies the single mandatory flag set from the design (v0.4, "Chip families"):
#   STM32: FPU flags from the board's CPU, C++17 and C++-only flags, CubeMX mode define.
#   ESP-IDF: nothing on the compiler; -Os comes from the template's sdkconfig.defaults.
# Toolchain pinning (GCC 12.3 for STM32) cannot happen here; it lives in platformio.ini.
Import("env")  # noqa: F821  (SCons injects it)

board = env.BoardConfig()  # noqa: F821
frameworks = env.GetProjectOption("framework", [])  # noqa: F821
if isinstance(frameworks, str):
    frameworks = [frameworks]

FPU = {  # build.cpu -> float ABI flags (data: chipdata/families.json)
    "cortex-m4": ["-mfloat-abi=hard", "-mfpu=fpv4-sp-d16"],
    "cortex-m7": ["-mfloat-abi=hard", "-mfpu=fpv5-sp-d16"],
    "cortex-m33": ["-mfloat-abi=hard", "-mfpu=fpv5-sp-d16"],
}
CXX = ["-std=gnu++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-fno-use-cxa-atexit"]

if "stm32cube" in frameworks:
    fpu = FPU.get(board.get("build.cpu", ""), [])
    mode = env.GetProjectOption("custom_verino_pins", "auto")  # noqa: F821
    defines = [("VR_MODE_IOC", 1)] if mode == "ioc" else []
    env.Append(CCFLAGS=fpu, LINKFLAGS=fpu, CXXFLAGS=CXX, CPPDEFINES=defines)  # noqa: F821
    print(f"verino: stm32cube, cpu={board.get('build.cpu', '?')}, fpu={'on' if fpu else 'off'}, pins={mode}")
elif "espidf" in frameworks:
    print("verino: espidf (compiler flags left to ESP-IDF; see template sdkconfig.defaults)")
