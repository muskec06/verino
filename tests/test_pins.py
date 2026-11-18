import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pins  # noqa: E402


def solve(board, devices, wifi=True):
    return {a.name: a for a in pins.solve(pins.load_board(board), devices, wifi)}


GREENHOUSE = [
    {"name": "i2c_sda", "role": "i2c_sda"}, {"name": "i2c_scl", "role": "i2c_scl"},
    {"name": "led", "role": "output"}, {"name": "btn", "role": "input_irq"},
    {"name": "soil", "role": "adc"}, {"name": "relay", "role": "output"},
]


@pytest.mark.parametrize("board", ["esp32dev", "esp32-s3-devkitc-1"])
def test_never_uses_module_flash_or_taken_pins(board):
    b = pins.load_board(board)
    used = {a.gpio for a in pins.solve(b, GREENHOUSE, True)}
    assert not used & set(b.blocked)


def test_wroom32_flash_pins_are_blocked():
    # GPIO6-11 are not reserved in the chip data (ESP32-D0WD-V3); the board table must block them.
    assert set(range(6, 12)) <= set(pins.load_board("esp32dev").blocked)


def test_board_defaults_are_preferred():
    r = solve("esp32dev", GREENHOUSE)
    assert (r["i2c_sda"].gpio, r["i2c_scl"].gpio, r["led"].gpio) == (21, 22, 2)
    r = solve("esp32-s3-devkitc-1", GREENHOUSE)
    assert (r["i2c_sda"].gpio, r["i2c_scl"].gpio) == (8, 9)


def test_adc_uses_adc1_when_wifi_is_on():
    for board in ("esp32dev", "esp32-s3-devkitc-1"):
        assert solve(board, GREENHOUSE, wifi=True)["soil"].function.startswith("ADC1")


def test_input_only_pins_are_never_outputs():
    b = pins.load_board("esp32dev")
    outputs = [{"name": f"o{i}", "role": "output"} for i in range(12)]
    for a in pins.solve(b, outputs, True):
        assert b.gpio[a.gpio].get("is_output") is not False


def test_strapping_pin_gets_a_note():
    assert any("strapping" in n for n in solve("esp32dev", GREENHOUSE)["led"].notes)


def test_locked_pin_is_respected_and_bad_lock_fails():
    r = solve("esp32dev", [{"name": "led", "role": "output", "gpio": 4}])
    assert r["led"].gpio == 4
    with pytest.raises(SystemExit):
        solve("esp32dev", [{"name": "led", "role": "output", "gpio": 34}])  # input-only
    with pytest.raises(SystemExit):
        solve("esp32dev", [{"name": "led", "role": "output", "gpio": 6}])   # module flash


def test_output_is_deterministic(tmp_path):
    brief = ROOT / "examples" / "briefs" / "greenhouse-s3.yaml"
    a, b = tmp_path / "a.h", tmp_path / "b.h"
    pins.main(["solve", str(brief), "--out", str(a)])
    pins.main(["solve", str(brief), "--out", str(b)])
    assert a.read_bytes() == b.read_bytes()


def test_pins_h_passes_the_solved_i2c_pins_to_the_bus():
    # The backend takes the pins from the descriptor; a bare bus number would let the
    # firmware use different pins than the solver chose.
    b = pins.load_board("esp32-s3-devkitc-1")
    h = pins.render_pins_h(b, pins.solve(b, GREENHOUSE, True))
    assert "constexpr vr::I2cBus I2C_MAIN{0, 8, 9};" in h
