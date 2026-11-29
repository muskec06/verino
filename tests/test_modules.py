"""chipdata/modules: every file passes tools/modules.py, and broken files are caught."""
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import modules  # noqa: E402

GOOD = """# Source: test.
module: m
name: Test module
vendor: Test
chip: bme280
bus: i2c
address: 0x77
address_options: {0x76: SDO to GND}
pins: [VIN, GND, SCL, SDA]
signals: {SCL: scl, SDA: sda}
supply: [3.0, 5.0]
"""


def test_repository_modules_pass():
    assert modules.main(["check"]) == 0


def test_catalog():
    m = {x["module"]: x for x in modules.load_all()}
    assert m["adafruit_bme280"]["address"] == 0x77
    assert m["adafruit_bme280"]["address_options"] == {0x76: "SDO to GND, or the ADDR jumper closed"}


def test_good(tmp_path):
    p = tmp_path / "m.yaml"
    p.write_text(GOOD)
    assert modules.check_module(p) == []


@pytest.mark.parametrize("change, error", [
    (("# Source: test.", "# test."), "Source"),
    (("bus: i2c", "bus: can"), "is not one of"),
    (("address: 0x77\n", ""), "default 'address'"),
    (("{0x76: SDO to GND}", "{0x77: SDO to VDD}"), "also listed"),
    (("[VIN, GND, SCL, SDA]", "[VIN, GND, SCL, SCL]"), "appears twice"),
    (("SDA: sda}", "SDI: sda}"), "not in pins"),
    (("SCL: scl,", "SCL: clk,"), "is not one of"),
    (("[3.0, 5.0]", "[5.0, 3.0]"), "supply"),
    (("vendor: Test\n", ""), "missing 'vendor'"),
    (("{0x76: SDO to GND}", "{0x76: SDO, to GND}"), "quote it"),
])
def test_broken_twins(tmp_path, change, error):
    p = tmp_path / "m.yaml"
    p.write_text(GOOD.replace(*change))
    errs = modules.check_module(p)
    assert any(error in e for e in errs), errs
