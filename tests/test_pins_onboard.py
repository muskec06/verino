"""`gpio: onboard` in verino.yaml: the board's own LED and button (tools/pins.py on_board, chipdata/boards `onboard:`)."""
import sys
from pathlib import Path

import pytest
import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import pinpicker  # noqa: E402
import pins  # noqa: E402

BRIEF = "project: button\nboard: {}\npins:\n  - {{name: led, role: output, gpio: onboard}}\n  - {{name: button, role: input_pull, gpio: onboard}}\n"
WITH = {"led": ["output", "pwm"], "button": ["input_pull", "input", "input_irq"]}
BOARDS = {p.stem: yaml.safe_load(p.read_text()).get("onboard") or [] for p in sorted((ROOT / "chipdata" / "boards").glob("*.yaml"))}


def solve(board, *devices):
    b = pins.load_board(board)
    return b, pins.solve(b, [dict(zip(("name", "role", "gpio"), d)) for d in devices], wifi=False)


@pytest.mark.parametrize("board", ["nucleo_f401re", "nucleo_g071rb", "nucleo_l476rg"])
def test_the_button_examples_pins_come_from_the_solver(board, tmp_path):
    (tmp_path / "verino.yaml").write_text(BRIEF.format(board))
    assert pins.main(["solve", str(tmp_path / "verino.yaml"), "--out", str(tmp_path / "pins.h")]) == 0
    assert (tmp_path / "pins.h").read_text() == (ROOT / "examples" / "button" / "boards" / board / "pins.h").read_text()


@pytest.mark.parametrize("board", BOARDS)
def test_every_boards_led_and_button(board):
    for part, roles in WITH.items():
        first = next((p for p in BOARDS[board] if p["part"] == part), None)
        if not first:
            with pytest.raises(SystemExit, match=f"has no {part}"):
                solve(board, ("x", roles[0], "onboard"))
            continue
        b, (a,) = solve(board, ("x", roles[0], "onboard"))
        assert str(first["pin"]) in (str(a.gpio), pins.pin_name(b, a.gpio))
        assert f"on-board {first['name']}, active {first['active']}" in a.detail


def test_two_leds_and_no_third_on_a_board_with_two():
    b, res = solve("nucleo_c071rb", ("a", "output", "onboard"), ("b", "output", "onboard"))
    assert [pins.pin_name(b, a.gpio) for a in res] == ["PA5", "PC9"]
    with pytest.raises(SystemExit, match="no free led"):
        solve("nucleo_c071rb", *[(n, "output", "onboard") for n in "abc"])
    with pytest.raises(SystemExit, match="on-board part, and a adc has none"):
        solve("nucleo_c071rb", ("a", "adc", "onboard"))


def test_a_pin_named_by_hand_is_not_given_twice():
    b, res = solve("nucleo_c071rb", ("a", "output", "PA5"), ("b", "output", "onboard"))
    assert [pins.pin_name(b, a.gpio) for a in res] == ["PA5", "PC9"]


def test_the_board_keeps_them_until_they_are_asked_for():
    b, res = solve("nucleo_f401re", ("led", "output", None), ("button", "input_pull", None))
    assert not {pins.pin_name(b, a.gpio) for a in res} & {"PA5", "PC13"}
    b, res = solve("nucleo_f401re", ("button", "input_pull", "PC13"))   # by its pin: refused until change note 0041
    assert pins.pin_name(b, res[0].gpio) == "PC13"
    with pytest.raises(SystemExit, match="console|COM port"):
        solve("nucleo_f401re", ("x", "output", "PA2"))


def test_the_pin_picker_keeps_the_word(tmp_path):
    f = tmp_path / "verino.yaml"
    f.write_text("project: x\nboard: esp32dev\npins:\n  - {name: btn, role: input_pull, gpio: onboard}\n  - {name: led, role: output}\n")
    state = pinpicker.state(f)
    assert state["result"]["ok"] and state["result"]["pins"][0]["gpio"] == 0 and state["locks"] == {}
    pinpicker.save(f, "esp32dev", {"led": 4})
    assert yaml.safe_load(f.read_text())["pins"] == [{"name": "btn", "role": "input_pull", "gpio": "onboard"}, {"name": "led", "role": "output", "gpio": 4}]
    pinpicker.save(f, "esp32dev", {"btn": 5})
    assert yaml.safe_load(f.read_text())["pins"][0]["gpio"] == 5
