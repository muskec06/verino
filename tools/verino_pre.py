# Verino project pre-script: platformio.ini -> extra_scripts = pre:tools/verino_pre.py
# It must run as a *project* pre-script: flags appended from a library extraScript reach the
# framework but not the project sources (measured, change note 0001).
#
# Data: chipdata/families.json of the Verino library. This file also carries an identical
# fallback copy (FALLBACK below; tests/test_families.py keeps them equal) because a user
# project's copy of this script may run before PlatformIO has installed the library.
#
# STM32: FPU flags from the board's CPU, C++17 and C++-only flags, CubeMX-mode define, and a
#   generated vr_hal.h (HAL header of the series, board clock and console, stand-alone support).
# ESP-IDF: nothing on the compiler (-Os comes from the template's sdkconfig.defaults); with
#   custom_verino_pins = auto it solves verino.yaml into include/pins.h before the build (tools/pins.py from the library).
# Pins (every framework, custom_verino_pins = auto, which is the default): `pio run -t pins`, `-t sim-board`, on the ESP32 family `-t pinpicker`.
#   The build itself solves on the other chips too, when verino.yaml names the board of the environment.
# Arduino layer (every framework): custom_verino_arduino = yes adds src/arduino of the library to the
#   include path and defines ARDUINO=10819 and VR_ARDUINO_COMPAT, so Arduino libraries build unchanged
#   (registry libraries also need lib_compat_mode = off: they declare the arduino framework).
# Link-time optimisation (STM32 only): custom_verino_lto = yes compiles everything with -flto and repeats
#   -Os -ffunction-sections -fdata-sections on the link line (with LTO, code is generated at link time;
#   without them --gc-sections has nothing to drop and the firmware grows: +17 % measured). Weather on the
#   BlackPill: 14 448 -> 12 136 B (-16 %). ESP-IDF builds its components itself, so the option is ignored there.
# Drivers (every framework): `drivers:` in verino.yaml must be in lib/; `pio run -t drivers`
#   copies them and those that `devices:` names from verino-drivers (tools/drivers.py sync from the library).
# Web assets (every framework): a project with a web/ folder gets include/web_assets.h before each build,
#   every file gzip-compressed (tools/web_assets.py of the library), for verino_web.h's WebServer::asset().
# Toolchain pinning (GCC 12.3 for STM32) cannot happen here; it lives in platformio.ini.
import inspect
import json
import re
import subprocess
import sys
from pathlib import Path

Import("env")  # noqa: F821  (SCons injects it)

FALLBACK = {
    "cxxflags": ["-std=gnu++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-fno-use-cxa-atexit"],
    "fpu": {
        "cortex-m0": [], "cortex-m0plus": [], "cortex-m3": [],
        "cortex-m4": ["-mfloat-abi=hard", "-mfpu=fpv4-sp-d16"],
        "cortex-m7": ["-mfloat-abi=hard", "-mfpu=fpv5-sp-d16"],
        "cortex-m33": ["-mfloat-abi=hard", "-mfpu=fpv5-sp-d16"],
    },
    "series": {
        "STM32C0": {"hal": "stm32c0xx_hal.h", "i2c": "v2"},
        "STM32F0": {"hal": "stm32f0xx_hal.h", "i2c": "v2"},
        "STM32F1": {"hal": "stm32f1xx_hal.h", "i2c": "v1"},
        "STM32F2": {"hal": "stm32f2xx_hal.h", "i2c": "v1"},
        "STM32F3": {"hal": "stm32f3xx_hal.h", "i2c": "v2"},
        "STM32F4": {"hal": "stm32f4xx_hal.h", "i2c": "v1"},
        "STM32F7": {"hal": "stm32f7xx_hal.h", "i2c": "v2"},
        "STM32G0": {"hal": "stm32g0xx_hal.h", "i2c": "v2"},
        "STM32G4": {"hal": "stm32g4xx_hal.h", "i2c": "v2"},
        "STM32H7": {"hal": "stm32h7xx_hal.h", "i2c": "v2"},
        "STM32L0": {"hal": "stm32l0xx_hal.h", "i2c": "v2"},
        "STM32L1": {"hal": "stm32l1xx_hal.h", "i2c": "v1"},
        "STM32L4": {"hal": "stm32l4xx_hal.h", "i2c": "v2"},
        "STM32U5": {"hal": "stm32u5xx_hal.h", "i2c": "v2"},
        "STM32WB": {"hal": "stm32wbxx_hal.h", "i2c": "v2"},
    },
    "standalone": {"STM32F411xE": {"af": "f411", "sysclk_hz": 100000000,
                                   "vrefint_cal_addr": "0x1FFF7A2A", "vrefint_cal_mv": 3300},
                   "STM32F446xx": {"af": "f446", "sysclk_hz": 100000000,
                                   "vrefint_cal_addr": "0x1FFF7A2A", "vrefint_cal_mv": 3300},
                   "STM32G071xx": {"af": "g071", "sysclk_hz": 64000000,
                                   "vrefint_cal_addr": "0x1FFF75AA", "vrefint_cal_mv": 3000},
                   "STM32F103xB": {"af": "f103", "sysclk_hz": 72000000,
                                   "vrefint_cal_addr": "0x0", "vrefint_cal_mv": 1200},
                   "STM32F401xC": {"af": "f401", "sysclk_hz": 84000000,
                                   "vrefint_cal_addr": "0x1FFF7A2A", "vrefint_cal_mv": 3300},
                   "STM32F401xE": {"af": "f401", "sysclk_hz": 84000000,
                                   "vrefint_cal_addr": "0x1FFF7A2A", "vrefint_cal_mv": 3300},
                   "STM32L476xx": {"af": "l476", "sysclk_hz": 80000000,
                                   "vrefint_cal_addr": "0x1FFF75AA", "vrefint_cal_mv": 3000},
                   "STM32L432xx": {"af": "l432", "sysclk_hz": 80000000,
                                   "vrefint_cal_addr": "0x1FFF75AA", "vrefint_cal_mv": 3000},
                   "STM32F767xx": {"af": "f767", "sysclk_hz": 216000000,
                                   "vrefint_cal_addr": "0x1FF0F44A", "vrefint_cal_mv": 3300},
                   "STM32G474xx": {"af": "g474", "sysclk_hz": 170000000,
                                   "vrefint_cal_addr": "0x1FFF75AA", "vrefint_cal_mv": 3000},
                   "STM32C071xx": {"af": "c071", "sysclk_hz": 48000000,
                                   "vrefint_cal_addr": "0x1FFF756A", "vrefint_cal_mv": 3000},
                   "STM32H743xx": {"af": "h743", "sysclk_hz": 400000000,
                                   "vrefint_cal_addr": "0x1FF1E860", "vrefint_cal_mv": 3300}},
    "boards": {
        "blackpill_f411ce": {"log_uart": 1, "hse_hz": 25000000},
        "nucleo_f411re": {"log_uart": 2, "hse_hz": 0},
        "nucleo_f446re": {"log_uart": 2, "hse_hz": 0},
        "nucleo_g071rb": {"log_uart": 2, "hse_hz": 0},
        "bluepill_f103c8": {"log_uart": 1, "hse_hz": 8000000},
        "nucleo_f401re": {"log_uart": 2, "hse_hz": 0},
        "blackpill_f401cc": {"log_uart": 1, "hse_hz": 25000000},
        "nucleo_l476rg": {"log_uart": 2, "hse_hz": 0},
        "nucleo_l432kc": {"log_uart": 2, "hse_hz": 0},
        "nucleo_f767zi": {"log_uart": 3, "hse_hz": 0},
        "nucleo_g474re": {"log_uart": 2, "hse_hz": 0},
        "nucleo_c071rb": {"log_uart": 2, "hse_hz": 0},
        "nucleo_h743zi": {"log_uart": 3, "hse_hz": 0},
    },
}


def strip_comments(d):
    if isinstance(d, dict):
        return {k: strip_comments(v) for k, v in d.items() if not k.startswith("_")}
    return d


def verino_roots(env):
    """Candidate Verino library roots: this script's repository, then the installed library."""
    here = None
    try:
        here = Path(inspect.getframeinfo(inspect.currentframe()).filename).resolve().parent
    except (TypeError, ValueError):
        pass
    if here:
        yield here.parent
    libdeps = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV")
    if libdeps.is_dir():
        for d in sorted(libdeps.iterdir()):                       # installed from git/registry
            if d.is_dir():
                yield d
        for link in sorted(libdeps.glob("*.pio-link")):            # lib_deps = symlink://...
            try:
                uri = json.loads(link.read_text())["spec"]["uri"]
            except (ValueError, KeyError):
                continue
            if uri.startswith("symlink://"):
                target = Path(uri[len("symlink://"):])
                yield target if target.is_absolute() else Path(env.subst("$PROJECT_DIR")) / target


def find_verino(env, relative):
    """First Verino root that has `relative` (e.g. tools/pins.py), or None."""
    for root in verino_roots(env):
        if (root / relative).is_file():
            return root
    return None


def find_families(env):
    """chipdata/families.json from the repository or the installed library."""
    root = find_verino(env, "chipdata/families.json")
    if root:
        c = root / "chipdata" / "families.json"
        return strip_comments(json.loads(c.read_text())["stm32"]), str(c)
    return FALLBACK, "built-in copy"


def pinpicker(env):
    """`pio run -t pinpicker`: tools/pinpicker.py of the library on the project's verino.yaml."""
    root = find_verino(env, "tools/pinpicker.py")
    brief = Path(env.subst("$PROJECT_DIR")) / "verino.yaml"
    if not root or not brief.is_file():
        print("verino: pinpicker needs the Verino library and a verino.yaml")
        env.Exit(1)
    subprocess.run([sys.executable, str(root / "tools" / "pinpicker.py"), str(brief)], check=False)


def web_assets(env):
    """A project with web/: its files gzip-compressed into include/web_assets.h (only rewritten on a change)."""
    project = Path(env.subst("$PROJECT_DIR"))
    if not (project / "web").is_dir():
        return
    root = find_verino(env, "tools/web_assets.py")
    if not root:
        print("verino: web/ needs tools/web_assets.py of the Verino library; run `pio pkg install` once")
        env.Exit(1)
    r = subprocess.run([sys.executable, str(root / "tools" / "web_assets.py"), str(project)], check=False)
    if r.returncode:
        env.Exit(1)


def solve_pins(env, force=False):
    """custom_verino_pins = auto: verino.yaml -> include/pins.h (+ the esp-gpio-tool check
    file in .pio/verino/<env>/) whenever the brief (or a driver of its `devices:`) is newer than pins.h or the check file is missing.
    A solver error stops the build."""
    project = Path(env.subst("$PROJECT_DIR"))
    brief, out = project / "verino.yaml", project / "include" / "pins.h"
    # Outside $BUILD_DIR: the ESP-IDF build may recreate that folder after this script ran
    # (espressif32 8.x does on the first configure), and the check file must survive the build.
    check = Path(env.subst("$PROJECT_WORKSPACE_DIR")) / "verino" / env.subst("$PIOENV") / "pins.check.yaml"
    if not brief.is_file():
        if force:
            print("verino: no verino.yaml in the project, so there are no pins to solve")
            env.Exit(1)
        return
    esp = env.get("PIOPLATFORM") == "espressif32"   # the check file is for a tool that knows Espressif's chips only
    named = re.search(r"^board:\s*[\"']?([\w.-]+)", brief.read_text(), re.M)
    if named and named.group(1) != env.subst("$BOARD") and not esp:
        if not force:
            return   # the brief is for another environment of this project
        print(f"verino: verino.yaml is for {named.group(1)}, this environment builds for {env.subst('$BOARD')}")
    if out.is_file() and "Generated by tools/pins.py" not in out.read_text():
        print("verino: include/pins.h is hand-written; leaving it (delete it to let the solver write it)")
        return
    newest = brief.stat().st_mtime
    if "devices:" in brief.read_text():   # their pins come from the drivers' manifests; the stamp has the time of the fetch
        newest = max([newest, *(f.stat().st_mtime for n in ("library.json", ".verino-driver.json") for f in project.glob(f"lib/*/{n}"))])
    if not force and out.is_file() and (check.is_file() or not esp) and out.stat().st_mtime >= newest:
        return
    root = find_verino(env, "tools/pins.py")
    if not root:
        print("verino: ERROR the Verino library is not installed yet, so pins cannot be solved. "
              "Run `pio pkg install` once, then build again.")
        env.Exit(1)
    if not esp and not force and named and not (root / "chipdata" / "boards" / f"{named.group(1)}.yaml").is_file():
        return   # a board that the solver does not know: the pins are the project's own
    try:
        import yaml  # noqa: F401  (the solver reads YAML; PlatformIO does not ship it)
    except ImportError:
        print("verino: installing pyyaml into PlatformIO's Python for the pin solver")
        subprocess.run([sys.executable, "-m", "pip", "install", "-q", "pyyaml"], check=False)
    # the ESP-IDF configuration the build uses, for the PSRAM check (brief `ext_ram: true`)
    m = re.search(r"-DSDKCONFIG_DEFAULTS=(\S+)", env.GetProjectOption("board_build.cmake_extra_args", ""))
    sdk = [project / f for f in (m.group(1).strip("\"'").split(";") if m else ["sdkconfig.defaults"])]
    r = subprocess.run([sys.executable, str(root / "tools" / "pins.py"), "solve", str(brief),
                        "--out", str(out)] + (["--check-yaml", str(check)] if esp else []) + [a for f in sdk for a in ("--sdkconfig", str(f))],
                       capture_output=True, text=True)
    sys.stdout.write("".join(f"verino pins: {line}\n" for line in r.stdout.splitlines()))
    if r.returncode != 0:
        sys.stdout.write(r.stderr)
        print("verino: ERROR the pin solver failed; change verino.yaml (roles, gpio locks) and build again")
        env.Exit(1)
    print("verino: wrote include/pins.h" + (f"; check it with: espins-cli check {check}" if esp else ""))


def sim_board(env):
    """pio run -t sim-board: verino.yaml -> sim/board.yaml, the board file of a Simora scenario."""
    project = Path(env.subst("$PROJECT_DIR"))
    root = find_verino(env, "tools/pins.py")
    if not (project / "verino.yaml").is_file() or not root:
        print("verino: ERROR sim-board needs verino.yaml and the Verino library (pio pkg install)")
        env.Exit(1)
    r = subprocess.run([sys.executable, str(root / "tools" / "pins.py"), "sim-board", str(project / "verino.yaml"),
                        "--out", str(project / "sim" / "board.yaml")], capture_output=True, text=True)
    sys.stdout.write(r.stdout + r.stderr)
    if r.returncode:
        env.Exit(1)


def drivers(env, fetch=False):
    """verino.yaml `drivers:` and the drivers of `devices:` -> lib/<name>/. fetch=True copies them (pio run -t drivers); otherwise
    a listed driver missing from lib/ stops the build with the command that fixes it, and a device's is told."""
    project = Path(env.subst("$PROJECT_DIR"))
    brief = project / "verino.yaml"
    if not brief.is_file() or not re.search(r"^(drivers|devices):", brief.read_text(), re.M):
        return
    root = find_verino(env, "tools/drivers.py")
    if not root:
        if fetch:
            print("verino: ERROR the Verino library is not installed yet. Run `pio pkg install` once.")
            env.Exit(1)
        return
    tool = [sys.executable, str(root / "tools" / "drivers.py")]
    if fetch:
        r = subprocess.run(tool + ["sync", "--project", str(project)], capture_output=True, text=True)
        sys.stdout.write("".join(f"verino drivers: {line}\n" for line in r.stdout.splitlines()))
        if r.returncode:
            sys.stdout.write(r.stderr)
            env.Exit(1)
        return
    import importlib.util
    spec = importlib.util.spec_from_file_location("verino_drivers", root / "tools" / "drivers.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    gone = mod.missing(project)
    if gone:
        print(f"verino: ERROR verino.yaml lists drivers that are not in lib/: {', '.join(gone)}. "
              "Run `pio run -t drivers` to copy them from verino-drivers.")
        env.Exit(1)
    if gone := mod.missing(project, devices=True):
        print(f"verino: the devices of verino.yaml use {', '.join(gone)}, which lib/ does not have; `pio run -t drivers` copies what verino-drivers has")


def hal_header(stm, line, board_id, mode, flash_size=0):
    """Text of the generated vr_hal.h."""
    series = stm["series"].get(line[:7])
    sa = stm["standalone"].get(line)
    b = stm["boards"].get(board_id, {})
    out = ["// Generated by tools/verino_pre.py from chipdata/families.json. Do not edit.", "#pragma once"]
    if not series:
        out.append(f'#error "Verino: {line} is not in chipdata/families.json (series {line[:7]}). Add the series there."')
        return "\n".join(out) + "\n"
    ll_adc = series["hal"].replace("_hal.h", "_ll_adc.h")
    out += [f"#define VR_STM32_SERIES_{line[5:7]} 1", f'#define VR_STM32_LINE "{line}"',
            f"#define VR_STM32_I2C_{series['i2c'].upper()} 1", f'#include "{series["hal"]}"',
            f'#if __has_include("{ll_adc}")', "#pragma GCC diagnostic push",
            '#pragma GCC diagnostic ignored "-Wunused-parameter"   // L1 LL_ADC_DMA_GetRegAddr, vendor code',
            f'#include "{ll_adc}"   // VREFINT_CAL_ADDR / VREFINT_CAL_VREF', "#pragma GCC diagnostic pop", "#endif"]
    if mode == "ioc":
        return "\n".join(out) + "\n"
    if not sa:
        supported = ", ".join(sorted(stm["standalone"]))
        out.append(f'#error "Verino: stand-alone mode supports only {supported} (phase A). For {line} use CubeMX mode: '
                   'set custom_verino_pins = ioc in platformio.ini and generate the project from a .ioc (see skills/verino/SKILL.md)."')
        return "\n".join(out) + "\n"
    out += [f'#define VR_STM32_AF_HEADER "stm32_af_{sa["af"]}.h"',
            f"#define VR_SYSCLK_HZ {sa['sysclk_hz']}u",
            f"#define VR_HSE_HZ {b.get('hse_hz', 0)}u   // 0: internal HSI",
            f"#define VR_FLASH_SIZE {int(flash_size)}u   // bytes the board's linker script gives the program (0: unknown)",
            f"#define VR_VREFINT_CAL_ADDR {sa['vrefint_cal_addr']}u   // factory VREFINT reading (uint16_t)",
            f"#define VR_VREFINT_CAL_MV {sa['vrefint_cal_mv']}u      // VDDA during that reading",
            "#ifndef VR_LOG_UART_PORT",
            f"#define VR_LOG_UART_PORT {b.get('log_uart', 1)}",
            "#endif"]
    return "\n".join(out) + "\n"


def uses_rtos(env):
    """True when the project includes verino_rtos.h (custom_verino_rtos = yes or no overrides): FreeRTOS joins the build then."""
    want = str(env.GetProjectOption("custom_verino_rtos", "auto")).strip().lower()
    if want != "auto":
        return want in ("yes", "true", "on", "1")
    inc = re.compile(r'^\s*#\s*include\s*[<"]verino_rtos\.h[>"]', re.M)
    dirs = {Path(env.subst(d)) for d in ("$PROJECT_SRC_DIR", "$PROJECT_INCLUDE_DIR")}
    return any(inc.search(f.read_text(errors="replace")) for d in dirs if d.is_dir() for f in d.rglob("*")
               if f.suffix in (".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".ino", ".ipp") and f.is_file())


def rtos_header(on, cpu):
    """Text of the generated vr_rtos.h (read by src/backends/rtos_kernel.h)."""
    out = ["/* Generated by tools/verino_pre.py. Do not edit. */", "#pragma once", f"#define VR_RTOS_KERNEL {int(on)}"]
    if cpu == "cortex-m7":
        out.append("#define VR_CORTEX_M7 1")
    return "\n".join(out) + "\n"


def write_rtos_header(env, gen, cpu):
    gen.mkdir(parents=True, exist_ok=True)
    text, target = rtos_header(uses_rtos(env), cpu), gen / "vr_rtos.h"
    if not target.is_file() or target.read_text() != text:   # an unchanged file keeps its time: nothing is built again
        target.write_text(text)


board = env.BoardConfig()  # noqa: F821
frameworks = env.GetProjectOption("framework", [])  # noqa: F821
if isinstance(frameworks, str):
    frameworks = [frameworks]

if "stm32cube" in frameworks:
    stm, source = find_families(env)  # noqa: F821
    cpu = board.get("build.cpu", "")
    fpu = stm["fpu"].get(cpu, [])
    mode = env.GetProjectOption("custom_verino_pins", "auto")  # noqa: F821
    line = board.get("build.product_line", "")
    board_id = env.subst("$BOARD")  # noqa: F821
    gen = Path(env.subst("$BUILD_DIR")) / "verino"  # noqa: F821
    gen.mkdir(parents=True, exist_ok=True)
    text = hal_header(stm, line, board_id, mode, board.get("upload.maximum_size", 0))
    target = gen / "vr_hal.h"
    if not target.is_file() or target.read_text() != text:
        target.write_text(text)
    if mode != "ioc":
        write_rtos_header(env, gen, cpu)  # noqa: F821
    defines = [("VR_MODE_IOC", 1)] if mode == "ioc" else []
    if board_id:   # VR_BOARD_NUCLEO_F401RE etc.: lets one app pick a board's pins (examples)
        defines.append((f"VR_BOARD_{re.sub(r'[^0-9A-Za-z]', '_', board_id).upper()}", 1))
    env.Append(CCFLAGS=fpu, LINKFLAGS=fpu, CXXFLAGS=stm["cxxflags"], CPPDEFINES=defines, CPPPATH=[str(gen)])  # noqa: F821
    if mode == "ioc":
        board_note = "clock and console from CubeMX"
    else:
        board_note = "known" if board_id in stm["boards"] else "unknown (HSI clock, console USART1)"
    print(f"verino: stm32cube {line}, cpu={cpu}, fpu={'on' if fpu else 'off'}, pins={mode}, "
          f"board={board_note}, data={source}")
    if mode != "ioc" and line not in stm["standalone"]:
        print(f"verino: {line} needs CubeMX mode (custom_verino_pins = ioc); the build will stop at vr_hal.h")
elif env.get("PIOPLATFORM") == "nxpimxrt":  # noqa: F821
    # NXP i.MX RT without a framework: the SoC files are vendored in chipdata/nxp/<soc>/ (change note 0010).
    root = find_verino(env, "chipdata/nxp/README.md")  # noqa: F821
    if not root:
        print("verino: ERROR the i.MX RT backend needs the Verino library (chipdata/nxp); run `pio pkg install` once")
        env.Exit(1)  # noqa: F821
    nxp = strip_comments(json.loads((root / "chipdata" / "families.json").read_text())["nxp"])  # noqa: F821
    board_id = env.subst("$BOARD")  # noqa: F821
    soc = next((k for k, v in nxp["socs"].items() if board_id in v["boards"]), None)
    if not soc:
        print(f"verino: ERROR board {board_id} is not in chipdata/families.json (nxp.socs)")
        env.Exit(1)  # noqa: F821
    base = root / "chipdata" / "nxp" / soc
    fpu = nxp["fpu"].get(board.get("build.cpu", ""), [])
    gen = Path(env.subst("$BUILD_DIR")) / "verino"  # noqa: F821
    write_rtos_header(env, gen, board.get("build.cpu", ""))  # noqa: F821
    defines = [nxp["socs"][soc]["define"], "VR_BACKEND_MCUX", "__NO_SYSTEM_INIT", "__STARTUP_CLEAR_BSS", ("__START", "vr_start")]
    env.Append(CCFLAGS=fpu, LINKFLAGS=fpu, CXXFLAGS=nxp["cxxflags"], CPPDEFINES=defines,  # noqa: F821
               CPPPATH=[str(gen), str(base / "include")], ASFLAGS=fpu)
    # custom_verino_link = ram (default; code and data in TCM/OCRAM, for the simulator) | flash (FlexSPI NOR)
    link = env.GetProjectOption("custom_verino_link", "ram")  # noqa: F821
    ld = base / "gcc" / ("MIMXRT1064xxxxx_ram.ld" if link == "ram" else "MIMXRT1064xxxxx_flexspi_nor.ld")
    env.Replace(LDSCRIPT_PATH=str(ld))  # noqa: F821
    if link != "ram":   # the start-up code copies the functions that must not run from flash (vr::Settings) to the ITCM
        env.Append(CPPDEFINES=["__STARTUP_INITIALIZE_RAMFUNCTION"])  # noqa: F821
    env.Append(LINKFLAGS=["-Wl,--gc-sections"])  # noqa: F821
    env.BuildSources(str(Path(env.subst("$BUILD_DIR")) / "verino_startup"), str(base / "gcc"),  # noqa: F821
                     "-<*> +<startup_*.S>")
    print(f"verino: nxpimxrt {soc}, cpu={board.get('build.cpu', '')}, link={link}")
elif env.get("PIOPLATFORM") == "nordicnrf52" and not frameworks:  # noqa: F821
    # Nordic nRF52 without a framework: Nordic's MDK is vendored in chipdata/nordic/<soc>/ (change note 0022).
    root = find_verino(env, "chipdata/nordic/README.md")  # noqa: F821
    if not root:
        print("verino: ERROR the nRF52 backend needs the Verino library (chipdata/nordic); run `pio pkg install` once")
        env.Exit(1)  # noqa: F821
    nordic = strip_comments(json.loads((root / "chipdata" / "families.json").read_text())["nordic"])  # noqa: F821
    board_id = env.subst("$BOARD")  # noqa: F821
    soc = next((k for k, v in nordic["socs"].items() if board_id in v["boards"]), None)
    if not soc:
        print(f"verino: ERROR board {board_id} is not in chipdata/families.json (nordic.socs)")
        env.Exit(1)  # noqa: F821
    base = root / "chipdata" / "nordic" / soc
    chip = nordic["socs"][soc]
    fpu = nordic["fpu"].get(board.get("build.cpu", ""), [])
    gen = Path(env.subst("$BUILD_DIR")) / "verino"  # noqa: F821
    write_rtos_header(env, gen, board.get("build.cpu", ""))  # noqa: F821
    defines = [chip["define"], "VR_BACKEND_NRF52", ("__START", "vr_start")]
    defines += list(chip["boards"][board_id].items())   # console pins
    env.Append(CCFLAGS=fpu, LINKFLAGS=fpu, CXXFLAGS=nordic["cxxflags"], CPPDEFINES=defines,  # noqa: F821
               CPPPATH=[str(gen), str(base / "include")], ASFLAGS=fpu, LIBPATH=[str(base / "gcc")])
    env.Replace(LDSCRIPT_PATH=str(base / "gcc" / chip["ldscript"]))  # noqa: F821
    env.Append(LINKFLAGS=["-Wl,--gc-sections"])  # noqa: F821
    build = Path(env.subst("$BUILD_DIR"))  # noqa: F821
    env.BuildSources(str(build / "verino_startup"), str(base / "gcc"), "-<*> +<gcc_startup_*.S>")  # noqa: F821
    env.BuildSources(str(build / "verino_system"), str(base / "src"), f"-<*> +<system_{soc}.c>")  # noqa: F821
    print(f"verino: nordicnrf52 {soc}, cpu={board.get('build.cpu', '')}, fpu={'on' if fpu else 'off'}")
elif env.get("PIOPLATFORM") == "numicro" and not frameworks:  # noqa: F821
    # Nuvoton NuMicro M031/M032 without a framework: Nuvoton's headers are vendored in chipdata/nuvoton/<series>/ (change note 0037).
    root = find_verino(env, "chipdata/nuvoton/README.md")  # noqa: F821
    if not root:
        print("verino: ERROR the NuMicro backend needs the Verino library (chipdata/nuvoton); run `pio pkg install` once")
        env.Exit(1)  # noqa: F821
    nuvoton = strip_comments(json.loads((root / "chipdata" / "families.json").read_text())["nuvoton"])  # noqa: F821
    board_id = env.subst("$BOARD")  # noqa: F821
    series = next((k for k, v in nuvoton["series"].items() if board_id in v["boards"]), None)
    if not series:
        print(f"verino: ERROR board {board_id} is not in chipdata/families.json (nuvoton.series)")
        env.Exit(1)  # noqa: F821
    base = root / "chipdata" / "nuvoton" / series
    build = Path(env.subst("$BUILD_DIR"))  # noqa: F821
    # The clock is the internal 48 MHz oscillator, so Nuvoton's SystemInit() (the crystal's gain) is not needed.
    defines = ["VR_BACKEND_NUMICRO", "__NO_SYSTEM_INIT", "__STARTUP_CLEAR_BSS", ("__START", "vr_start")]
    defines += list(nuvoton["series"][series]["boards"][board_id].items())   # console pins
    env.Append(CXXFLAGS=nuvoton["cxxflags"], CPPDEFINES=defines, CPPPATH=[str(base / "include")])  # noqa: F821
    script = (base / "gcc" / "gcc_arm_128k.ld").read_text()   # Nuvoton's, with this chip's memory
    for region, key in (("FLASH", "upload.maximum_size"), ("RAM", "upload.maximum_ram_size")):
        script = re.sub(rf"(?m)^(\s*{region}\s*\(\w+\)\s*:\s*ORIGIN = \w+, LENGTH = )\w+", rf"\g<1>{int(board.get(key)):#x}", script)
    # Added: functions that run from RAM (they wait for the flash) and a section that a restart leaves alone (VR_KEEP).
    script = script.replace("*(.data*)", "*(.data*)\n\t\t*(.ramfunc*)")
    script = script.replace("\t.heap (COPY):", "\t.noinit (NOLOAD) :\n\t{\n\t\t. = ALIGN(4);\n\t\t__noinit_start = .;\n\t\t*(.noinit*)\n"
                            "\t\t. = ALIGN(4);\n\t\t__noinit_end = .;\n\t} > RAM\n\n\t.heap (COPY):")
    ld = build / "verino" / "memory.ld"
    ld.parent.mkdir(parents=True, exist_ok=True)
    if not ld.is_file() or ld.read_text() != script:
        ld.write_text(script)
    env.Replace(LDSCRIPT_PATH=str(ld))  # noqa: F821
    env.BuildSources(str(build / "verino_startup"), str(base / "gcc"), "-<*> +<startup_*.S>")  # noqa: F821
    env.Append(LINKFLAGS=["-Wl,--no-warn-rwx-segments"], CPPPATH=[str(ld.parent)], CPPDEFINES=[("VR_FLASH_SIZE", hex(int(board.get("upload.maximum_size"))))])  # noqa: F821
    write_rtos_header(env, ld.parent, board.get("build.cpu", ""))  # noqa: F821
    print(f"verino: numicro {board.get('build.mcu', '')}, cpu={board.get('build.cpu', '')}")
elif env.get("PIOPLATFORM") == "atmelsam" and not frameworks:  # noqa: F821
    # Microchip SAM D21 without a framework: Microchip's headers are vendored in chipdata/microchip/<series>/ (change note 0044).
    root = find_verino(env, "chipdata/microchip/README.md")  # noqa: F821
    if not root:
        print("verino: ERROR the SAM D21 backend needs the Verino library (chipdata/microchip); run `pio pkg install` once")
        env.Exit(1)  # noqa: F821
    microchip = strip_comments(json.loads((root / "chipdata" / "families.json").read_text())["microchip"])  # noqa: F821
    board_id = env.subst("$BOARD")  # noqa: F821
    series = next((k for k, v in microchip["series"].items() if board_id in v["boards"]), None)
    if not series:
        print(f"verino: ERROR board {board_id} is not in chipdata/families.json (microchip.series)")
        env.Exit(1)  # noqa: F821
    base = root / "chipdata" / "microchip" / series
    build = Path(env.subst("$BUILD_DIR"))  # noqa: F821
    start, flash = int(str(board.get("upload.offset_address", "0")), 0), int(board.get("upload.maximum_size"))   # the bootloader keeps what is below
    script = next((base / "gcc").glob("*.ld")).read_text()   # Microchip's, with this board's memory
    script = re.sub(r"(?m)^ROM_ORIGIN = .*$", f"ROM_ORIGIN = {start:#x};", script)
    script = re.sub(r"(?m)^ROM_LENGTH = .*$", f"ROM_LENGTH = {flash - start:#x};", script)
    script = re.sub(r"(?m)^RAM_LENGTH = .*$", f"RAM_LENGTH = {int(board.get('upload.maximum_ram_size')):#x};", script)
    # A restart keeps .noinit (VR_KEEP). It is below the 4 KB of the stack: a bootloader that runs first has its data at the other end of the RAM.
    script = re.sub(r"(?m)^STACK_SIZE = .*$", "STACK_SIZE = DEFINED(STACK_SIZE) ? STACK_SIZE : 0x1000;", script)
    at = re.search(r"(?s)    \.noinit \(NOLOAD\) :.*?> ram\n", script)
    script = script.replace(at[0], "").replace("    /* stack section */", """    .noinit (ORIGIN(ram) + LENGTH(ram) - STACK_SIZE - SIZEOF(.noinit)) (NOLOAD) :
    {
        __noinit_start = .;
        *(.noinit .noinit.*)
        . = ALIGN(8);
        __noinit_end = .;
    } > ram

    /* stack section */""")
    ld = build / "verino" / "memory.ld"
    ld.parent.mkdir(parents=True, exist_ok=True)
    if not ld.is_file() or ld.read_text() != script:
        ld.write_text(script)
    defines = ["VR_BACKEND_SAMD21", ("VR_FLASH_SIZE", hex(flash))] + list(microchip["series"][series]["boards"][board_id].items())   # console pins
    env.Append(BUILD_UNFLAGS=["-std=gnu++11"])  # noqa: F821  (the platform adds it later on)
    env.Append(CXXFLAGS=microchip["cxxflags"], CPPDEFINES=defines, CPPPATH=[str(base / "include"), str(ld.parent)])  # noqa: F821
    env.Replace(LDSCRIPT_PATH=str(ld))  # noqa: F821
    env.BuildSources(str(build / "verino_startup"), str(base / "gcc"), "-<*> +<startup_*.c>")  # noqa: F821
    write_rtos_header(env, ld.parent, board.get("build.cpu", ""))  # noqa: F821
    print(f"verino: atmelsam {board.get('build.mcu', '')}, cpu={board.get('build.cpu', '')}")
elif "espidf" in frameworks:
    print("verino: espidf (compiler flags left to ESP-IDF; see template sdkconfig.defaults)")

from SCons.Script import COMMAND_LINE_TARGETS  # noqa: E402

if env.GetProjectOption("custom_verino_pins", "auto") == "auto":  # noqa: F821
    if not {"pins", "drivers"} & set(COMMAND_LINE_TARGETS):   # they solve themselves, or bring what the solver reads
        solve_pins(env)  # noqa: F821
    env.AddCustomTarget(  # noqa: F821
        "pins", None, lambda *args, **kwargs: solve_pins(env, force=True),  # noqa: F821
        title="Verino pins", description="Solve pins from verino.yaml into include/pins.h")
    if env.get("PIOPLATFORM") == "espressif32":  # noqa: F821
        env.AddCustomTarget(  # noqa: F821
            "pinpicker", None, lambda *args, **kwargs: pinpicker(env),  # noqa: F821
            title="Verino pinpicker", description="Pick pins by hand in a local web page (saves verino.yaml)")
    env.AddCustomTarget(  # noqa: F821
        "sim-board", None, lambda *args, **kwargs: sim_board(env),  # noqa: F821
        title="Verino sim-board", description="Write sim/board.yaml (Simora board) from verino.yaml")

if str(env.GetProjectOption("custom_verino_arduino", "no")).strip().lower() in ("yes", "true", "on", "1"):  # noqa: F821
    root = find_verino(env, "src/arduino/Arduino.h")  # noqa: F821
    if not root:
        print("verino: ERROR custom_verino_arduino needs the Verino library; run `pio pkg install` once")
        env.Exit(1)  # noqa: F821
    env.Append(CPPPATH=[str(root / "src" / "arduino")], CPPDEFINES=[("ARDUINO", 10819), "VR_ARDUINO_COMPAT"])  # noqa: F821
    print("verino: Arduino layer on (src/arduino, ARDUINO=10819)")

if str(env.GetProjectOption("custom_verino_lto", "no")).strip().lower() in ("yes", "true", "on", "1"):  # noqa: F821
    if "stm32cube" in frameworks:
        env.Append(CCFLAGS=["-flto"],  # noqa: F821
                   LINKFLAGS=["-flto", "-Os", "-ffunction-sections", "-fdata-sections"])
        print("verino: link-time optimisation on (-flto)")
    else:
        print("verino: custom_verino_lto is for stm32cube only; ignored for " + ", ".join(frameworks))

env.AddCustomTarget(  # noqa: F821
    "drivers", None, lambda *args, **kwargs: drivers(env, fetch=True),  # noqa: F821
    title="Verino drivers", description="Copy the drivers listed in verino.yaml into lib/")
if "drivers" not in COMMAND_LINE_TARGETS:
    drivers(env)  # noqa: F821
web_assets(env)  # noqa: F821
