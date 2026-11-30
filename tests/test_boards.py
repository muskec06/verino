"""chipdata/boards: every file passes tools/boards.py, and broken files are caught."""
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import boards  # noqa: E402

GOOD = """# Board test file.
# Source: test.
board: {name}
chip: esp32c3
header:
  J1: [GND, 3V3, 2, "TX:21"]
onboard:
  - {{pin: 2, part: led, active: low, name: LED}}
"""


def test_repository_boards_pass():
    assert boards.main(["check"]) == 0


def test_catalog_json_has_header_and_parts():
    b = {x["board"]: x for x in boards.load_all()}
    assert b["esp32-c3-devkitm-1"]["header"]["J3"][1] == {"label": "TX", "gpio": 21}
    assert b["blackpill_f411ce"]["family"] == "stm32"
    assert {"pin": "PC13", "part": "led", "active": "low", "name": "LED"} in b["blackpill_f411ce"]["onboard"]
    assert b["seeed_xiao_esp32c3"]["labels"]["D4"] == 6


def write(tmp_path, text, name="t"):
    p = tmp_path / f"{name}.yaml"
    p.write_text(text.format(name=name) if "{name}" in text else text)
    return p


def test_good_file(tmp_path):
    assert boards.check_board(write(tmp_path, GOOD)) == []


@pytest.mark.parametrize("change, error", [
    (("2, \"TX:21\"", "2, 2"), "appears twice"),
    (("2, \"TX:21\"", "2, 99"), "does not exist"),
    (("part: led", "part: lamp"), "is not one of"),
    (("active: low", "active: maybe"), "must be low or high"),
    (("pin: 2,", "pin: 5,"), "neither on the header"),
    (("# Source: test.", "# test."), "Source"),
    (("3V3, 2", "3V3, IO2"), "unknown header entry"),
])
def test_broken_file_twins(tmp_path, change, error):
    errs = boards.check_board(write(tmp_path, GOOD.replace(*change)))
    assert any(error in e for e in errs), errs


def test_name_must_match_file(tmp_path):
    p = tmp_path / "other.yaml"
    p.write_text(GOOD.format(name="t"))
    assert any("file name" in e for e in boards.check_board(p))


def test_pin_solver_takes_stm32_board():   # tools/pins_stm32.py; rules in tests/test_pins_stm32.py
    import pins
    board = pins.load_board("blackpill_f411ce")
    assert pins.is_stm32(board) and board.family == "f411"


def test_xiao_esp32s3_labels_and_led():
    b = {x["board"]: x for x in boards.load_all()}["seeed_xiao_esp32s3"]
    assert b["labels"]["D6"] == 43 and b["labels"]["D10"] == 9
    assert {"pin": 21, "part": "led", "active": "low", "name": "USER_LED"} in b["onboard"]
