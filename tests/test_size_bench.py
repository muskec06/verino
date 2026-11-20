"""bench/size/run.py: size parsing, the table and the comparison (no builds)."""
import importlib.util
from pathlib import Path

import pytest

spec = importlib.util.spec_from_file_location("size_bench", Path(__file__).resolve().parents[1] / "bench/size/run.py")
bench = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bench)

LOG = """Linking .pio/build/x/firmware.elf
RAM:   [=         ]   1.0% (used 1988 bytes from 131072 bytes)
Flash: [          ]   2.7% (used 14332 bytes from 524288 bytes)
"""


def entry(prog, flav, board, flash, ram):
    return {"program": prog, "flavour": flav, "board": board, "flash": flash, "ram": ram}


RESULT = {"verino": "v0.1.0", "date": "2026-11-19", "entries": [
    entry("weather", "Verino", "bp", 14332, 1988), entry("weather", "Arduino", "bp", 39376, 1848),
    entry("blink", "ESP-IDF", "esp", 150311, 12148)]}


def test_parse_sizes():
    assert bench.parse_sizes(LOG) == {"flash": 14332, "ram": 1988}
    with pytest.raises(ValueError):
        bench.parse_sizes("no size here")


def test_table_columns_and_ratio():
    md = bench.table(RESULT)
    assert "| Program | Board | Verino | Arduino | ESP-IDF | Verino vs Arduino (flash) |" in md   # no CubeMX column
    assert "| weather | bp | 14 332 / 1 988 | 39 376 / 1 848 | — | 36 % |" in md
    assert "| blink | esp | — | — | 150 311 / 12 148 | — |" in md


def test_compare_flags_only_verino_growth():
    new = {"entries": [entry("weather", "Verino", "bp", 15200, 1988), entry("weather", "Arduino", "bp", 45000, 1848)]}
    text, ok = bench.compare(new, RESULT, 5)
    assert not ok and "+868 B (+6.1 %)" in text and "<- flash more than 5 %" in text
    text, ok = bench.compare(new, RESULT, 10)
    assert ok
    text, ok = bench.compare(new, RESULT, None)
    assert ok


def test_compare_flags_ram_growth():
    new = {"entries": [entry("weather", "Verino", "bp", 14332, 2200)]}   # flash same, RAM +10.7 %
    text, ok = bench.compare(new, RESULT, 5)
    assert not ok and "RAM +212 B (+10.7 %)" in text and "<- RAM more than 5 %" in text


def test_matrix_projects_exist():
    root = Path(__file__).resolve().parents[1]
    for _, flav, _, project, env in bench.MATRIX:
        assert flav in bench.FLAVOURS
        ini = (root / project / "platformio.ini").read_text()
        assert f"[env:{env}]" in ini, (project, env)
