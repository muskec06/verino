"""Microchip SAM D21 (change note 0044): the generated pin table is current, and the chip's files are complete."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import update_samd21_pins as pins  # noqa: E402

CHIP = ROOT / "chipdata/microchip/samd21"


def test_the_pin_table_is_current():
    text = pins.SOURCE.read_text(encoding="latin-1")
    assert pins.header(text) == pins.TARGET.read_text()
    found = {(port, pin, signal): mux for port, pin, signal, mux in pins.functions(text)}
    # data sheet table 6-1, one line for each kind of row; PA8 has the non-maskable interrupt and no line of its own
    for row, mux in {("A", 22, "SERCOM3_PAD0"): 2, ("A", 22, "SERCOM5_PAD0"): 3, ("B", 22, "SERCOM5_PAD2"): 3, ("A", 2, "ADC_AIN0"): 1, ("A", 17, "TCC2_WO1"): 4,
                     ("A", 18, "TCC0_WO2"): 5, ("A", 14, "EIC_EXTINT14"): 0}.items():
        assert found[row] == mux, row
    assert not any(port == "A" and pin == 8 and "EXTINT" in signal for port, pin, signal in found)


def test_the_chips_files_are_there_with_their_licence():
    assert "Apache License" in (CHIP / "LICENSE").read_text()
    script = (CHIP / "gcc/samd21g18a_flash.ld").read_text()
    assert ".relocate" in script
    for f in ("include/samd21g18a.h", "include/core_cm0plus.h", "gcc/startup_samd21g18a.c", "NOTICE"):
        assert (CHIP / f).is_file()


def test_the_pre_script_still_finds_what_it_changes():
    """tools/verino_pre.py rewrites the memory, the stack and .noinit of Microchip's linker script by these lines."""
    script, pre = (CHIP / "gcc/samd21g18a_flash.ld").read_text(), (ROOT / "tools/verino_pre.py").read_text()
    for line in (r"(?m)^ROM_ORIGIN = .*$", r"(?m)^ROM_LENGTH = .*$", r"(?m)^RAM_LENGTH = .*$", r"(?m)^STACK_SIZE = .*$", r"(?s)    \.noinit \(NOLOAD\) :.*?> ram\n"):
        assert line in pre and len(re.findall(line, script)) == 1, line
    assert script.count("    /* stack section */") == 1
    assert pre == (ROOT / "template/tools/verino_pre.py").read_text()
