"""`devices:` in verino.yaml: the pins come from the drivers' manifests (tools/pins_devices.py)."""
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest
import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import pins  # noqa: E402

BOARDS = ["esp32dev", "blackpill_f411ce", "nrf52840_dk", "mimxrt1064_evk", "numaker_m032se", "zero"]
ALL = ["espressif32", "ststm32", "nordicnrf52", "nxpimxrt", "numicro", "atmelsam", "native"]
DRIVERS = {
    "sens": {"bus": "i2c", "platforms": ALL},
    "flash": {"bus": "spi", "platforms": ALL, "pins": {"cs": "spi_cs"}},
    "radio": {"bus": "spi", "platforms": ALL, "pins": {"cs": "spi_cs", "busy": "input", "reset": {"role": "output", "optional": True}}},
    "wire": {"bus": "gpio", "platforms": ALL, "pins": {"data": "output"}},
    "modem": {"bus": "uart", "platforms": ALL},
    "rmt": {"bus": "gpio", "platforms": ["espressif32"], "pins": {"pin": "output"}},
}


@pytest.fixture
def project(tmp_path, monkeypatch):
    monkeypatch.setenv("VERINO_DRIVERS", str(tmp_path / "none"))
    for name, d in DRIVERS.items():
        (tmp_path / "lib" / name).mkdir(parents=True)
        m = {"name": f"verino-{name}", "platforms": d["platforms"], "verino": {k: v for k, v in d.items() if k != "platforms"}}
        (tmp_path / "lib" / name / "library.json").write_text(json.dumps(m))
    return tmp_path


def run(project, text, board="esp32dev"):
    (project / "verino.yaml").write_text(f"project: x\nboard: {board}\n{text}")
    assert pins.main(["solve", str(project / "verino.yaml"), "--out", str(project / "pins.h")]) == 0
    return (project / "pins.h").read_text()


def names(text):
    return re.findall(r"^constexpr vr::\w+ (\w+)", text, re.M)


DEVICES = """devices:
  - {name: env, driver: sens}
  - {name: one, driver: flash}
  - {name: two, driver: flash}
  - {name: lora, driver: radio}
  - {name: probe, driver: wire}
  - {name: gsm, driver: modem}
"""
APP = """pins:
  - {name: led, role: output}
  - {name: btn, role: input_pull}
  - {name: fan, role: pwm, hz: 25000}
  - {name: knob, role: adc}
  - {name: rpm, role: counter}
"""


@pytest.mark.parametrize("board", BOARDS)
def test_names_of_drivers_are_enough(project, board):
    text = run(project, DEVICES, board)
    assert names(text) == ["ONE_CS", "TWO_CS", "LORA_CS", "LORA_BUSY", "PROBE_DATA", "I2C_MAIN", "SPI_MAIN", "UART_GSM"]
    numbers = re.findall(r"PinId \w+ = (\d+);", text)
    assert len(numbers) == len(set(numbers)) == 5
    assert "optional and not wired: reset" in text


def test_a_written_pin_wins(project):
    text = run(project, DEVICES + "pins:\n  - {name: two_cs, role: spi_cs, gpio: 13}\n  - {name: LORA_busy, gpio: 14}\n"
                                  "  - {name: data, role: i2c_sda, gpio: 25}\n")
    assert "TWO_CS = 13;" in text and re.search(r"LORA_BUSY = 14; +// input$", text, re.M) and "I2C_MAIN{0, 25, 22}" in text
    assert names(text).count("TWO_CS") == 1


def test_a_brief_with_all_pins_written_gets_no_more(project):
    pins_ = ("pins:\n  - {name: i2c_sda, role: i2c_sda}\n  - {name: i2c_scl, role: i2c_scl}\n  - {name: led, role: output}\n")
    plain, with_ = run(project, pins_), run(project, "devices:\n  - {name: env, driver: sens, bus: i2c, address: 0x76}\n" + pins_)
    assert with_.startswith(plain) and "Set-up" not in plain
    assert all(ln.startswith("//") for ln in with_[len(plain):].splitlines())


def test_buses_by_name_and_optional_pins(project):
    text = run(project, "devices:\n  - {name: env, driver: sens}\n  - {name: lora, driver: radio, bus: 'spi:far', optional: [reset]}\n  - {name: f, driver: flash}\n")
    assert {"SPI_FAR", "SPI_MAIN", "LORA_RESET", "F_CS"} <= set(names(text))
    assert "LORA_RESET" in names(run(project, "devices:\n  - {name: lora, driver: radio, optional: true}\n"))
    assert "LORA_RESET" in names(run(project, "devices:\n  - {name: lora, driver: radio}\npins:\n  - {name: lora_reset}\n"))


@pytest.mark.parametrize("device, expect", [
    ("{name: strip, driver: rmt}", "does not run on blackpill_f411ce (ststm32); it runs on espressif32"),
    ("{name: a, driver: flash, bus: i2c}", "talks spi"),
    ("{name: a, driver: radio, optional: [busy]}", "asks for the optional pin busy; the driver radio has reset"),
    ("{name: a, driver: flash}\n  - {name: A, driver: sens}", "two devices have the name a"),
])
def test_refused_with_a_sentence(project, device, expect):
    with pytest.raises(SystemExit) as e:
        run(project, f"devices:\n  - {device}\n", "blackpill_f411ce")
    assert expect in str(e.value)


def test_an_unknown_driver_is_told(project, capsys):
    assert names(run(project, "devices:\n  - {name: x, driver: nothere}\npins:\n  - {name: led, role: output}\n")) == ["LED"]
    assert "nothere is in neither lib/" in capsys.readouterr().out


def test_sim_board_takes_the_bus_from_the_driver(project):
    (project / "verino.yaml").write_text("project: x\nboard: esp32dev\n" + DEVICES)
    assert pins.main(["sim-board", str(project / "verino.yaml"), "--out", str(project / "board.yaml")]) == 0
    text = (project / "board.yaml").read_text()
    assert [p["name"] for p in yaml.safe_load(text)["parts"]] == ["env"] and "not wired: one (spi:main)" in text


@pytest.mark.skipif(not shutil.which("g++"), reason="needs a host compiler")
def test_the_set_up_lines_compile(project):
    encoder = "  - {name: ka, role: encoder_a, bus: dial}\n  - {name: kb, role: encoder_b, bus: dial}\n"
    text = run(project, DEVICES + APP + encoder)
    lines = [ln[5:] for ln in text.splitlines() if ln.startswith("//   ")]
    code = [ln for ln in lines if not ln.startswith("//")]
    assert len(code) == 9 and "vr::Encoder encoder_dial{pins::KA, pins::KB};" in code
    (project / "app.cpp").write_text('#include "pins.h"\n' + "\n".join(lines) + "\n")
    r = subprocess.run(["g++", "-std=c++17", "-fsyntax-only", f"-I{ROOT / 'src'}", str(project / "app.cpp")], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[:1500]
