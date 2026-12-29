"""Nuvoton NuMicro (change note 0037): the generated pin table is current, and the linker script takes the memory of the board."""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import update_nuvoton_pins as pins

TEXT = pins.SOURCE.read_text(encoding="latin-1")


def test_the_pin_table_is_current():
    assert pins.TARGET.read_text() == pins.header(TEXT)


def test_console_pins_are_in_the_header():
    found = pins.functions(TEXT)
    assert ("B", 13, "UART0_TXD", 6) in found and ("B", 12, "UART0_RXD", 6) in found
    assert ("B", 14, "UART0_TXD", 6) not in found


def test_every_verino_board_has_a_platformio_board_and_a_console():
    series = json.loads((ROOT / "chipdata/families.json").read_text())["nuvoton"]["series"]
    for name, chip in series.items():
        assert (ROOT / f"chipdata/nuvoton/{name}/include/NuMicro.h").is_file()
        for board, flags in chip["boards"].items():
            assert json.loads((ROOT / f"tools/platformio/numicro/boards/{board}.json").read_text())["upload"]["maximum_ram_size"] >= 2048
            pin = flags["VR_LOG_TX_PIN"]
            assert ("ABCDEFGH"[pin >> 4], pin & 15, f"UART{flags['VR_LOG_UART_PORT']}_TXD") in {f[:3] for f in pins.functions(TEXT)}


def test_the_linker_script_has_one_line_for_each_memory():
    script = (ROOT / "chipdata/nuvoton/m031/gcc/gcc_arm_128k.ld").read_text()
    for region in ("FLASH", "RAM"):
        assert len(re.findall(rf"(?m)^\s*{region}\s*\(\w+\)\s*:\s*ORIGIN = \w+, LENGTH = \w+", script)) == 1
