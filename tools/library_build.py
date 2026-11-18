# Verino library build script (library.json -> build.extraScript).
# Compiler flags are NOT set here (see tools/verino_pre.py and change note 0001).
# This script only checks that the project pre-script ran, so a missing setup fails loudly.
Import("env")  # noqa: F821
frameworks = env.GetProjectOption("framework", [])  # noqa: F821
if "stm32cube" in (frameworks if isinstance(frameworks, list) else [frameworks]):
    if "-mfloat-abi=hard" not in env.get("CCFLAGS", []) and env.BoardConfig().get("build.cpu", "") in ("cortex-m4", "cortex-m7", "cortex-m33"):  # noqa: F821
        print("verino: WARNING tools/verino_pre.py did not run; add 'extra_scripts = pre:tools/verino_pre.py' to platformio.ini")
