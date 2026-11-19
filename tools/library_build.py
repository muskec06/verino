# Verino library build script (library.json -> build.extraScript).
# Compiler flags are NOT set here (see tools/verino_pre.py and change note 0001).
# This script only checks that the project pre-script ran, so a missing setup fails with a
# clear message instead of "vr_hal.h: No such file or directory".
from pathlib import Path

Import("env")  # noqa: F821
frameworks = env.GetProjectOption("framework", [])  # noqa: F821
if "stm32cube" in (frameworks if isinstance(frameworks, list) else [frameworks]):
    if not (Path(env.subst("$BUILD_DIR")) / "verino" / "vr_hal.h").is_file():  # noqa: F821
        print("verino: ERROR tools/verino_pre.py did not run. Copy it from the Verino template and add "
              "'extra_scripts = pre:tools/verino_pre.py' to platformio.ini.")
        env.Exit(1)  # noqa: F821
