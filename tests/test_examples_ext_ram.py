"""examples/ext_ram: each board's generated pins.h and Simora board file are current, and each env's sdkconfig
fits the board's PSRAM (the same check tools/verino_pre.py runs when it solves a brief with `ext_ram: true`)."""
import configparser
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
EX = ROOT / "examples" / "ext_ram"
sys.path.insert(0, str(ROOT / "tools"))

import pins  # noqa: E402


def envs():
    ini = configparser.ConfigParser()
    ini.read(EX / "platformio.ini")
    for sec in ini.sections():
        if sec.startswith("env:"):
            sdk = re.search(r"-DSDKCONFIG_DEFAULTS=(\S+)", ini[sec]["board_build.cmake_extra_args"]).group(1)
            yield sec[4:], EX / sdk


def test_generated_files_are_current_and_sdkconfig_fits():
    seen = []
    for env, sdk in envs():
        brief = yaml.safe_load((EX / "boards" / env / "verino.yaml").read_text())
        assert brief["ext_ram"] is True
        board = pins.load_board(brief["board"])
        res = pins.solve(board, brief.get("pins", []), wifi=bool(brief.get("wifi", False)))
        assert (EX / "boards" / env / "pins.h").read_text() == pins.render_pins_h(board, res, ext_ram=True), env
        assert (EX / "sim" / f"board-{env}.yaml").read_text() == pins.render_sim_board(brief, board, res), env
        assert pins.check_ext_ram(board, sdk.read_text()) == [], env
        seen.append((env, pins.ext_ram_bytes(board)))
    assert dict(seen) == {"esp32s3_n8r8": 8 << 20, "esp32s3_n8r2": 2 << 20, "esp32c3": 0}


def test_a_swapped_sdkconfig_is_caught():
    # twin: the octal module built with the quad module's configuration
    board = pins.load_board("esp32-s3-wroom-1-n8r8")
    assert pins.check_ext_ram(board, (EX / "sdkconfig-s3-quad.defaults").read_text()) == [
        "esp32-s3-wroom-1-n8r8 has 8 MB octal PSRAM: add CONFIG_SPIRAM_MODE_OCT=y"]
