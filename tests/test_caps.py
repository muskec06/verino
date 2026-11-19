"""The capability tables (chipdata/caps, tools/update_caps.py) and the facts the backends assume.

The backends hard-code a few chip facts (which STM32 timers are 32 bit, the timer orders, the size of
the ESP32 slot arrays). These tests read those facts from the source and hold them against the
generated tables, so a backend and its chip data cannot drift apart.
"""
import json
import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import update_caps  # noqa: E402

CAPS = {p.stem: json.loads(p.read_text()) for p in (ROOT / "chipdata" / "caps").glob("*.json")}
STM32 = ROOT / "src" / "backends" / "stm32cube.cpp"
ESPIDF = ROOT / "src" / "backends" / "espidf.cpp"


def orders(src: str) -> list[list[int]]:
    return [[int(x) for x in m.split(",")] for m in re.findall(r"kOrder\[\] = \{([\d, ]+)\}", src)]


def test_every_espressif_chip_and_the_stm32_lines_have_a_table():
    chips = {p.stem for p in (ROOT / "chipdata" / "espressif").glob("esp32*.yaml")}
    assert chips <= set(CAPS)
    assert {"stm32f411ce", "stm32f411re"} <= set(CAPS)
    for name, c in CAPS.items():
        assert c["schema"] == update_caps.SCHEMA, name
        assert len(c["adc"]["channels"]) == c["adc"]["units"], name


def test_known_chip_facts():
    esp32, s3, c3 = CAPS["esp32"], CAPS["esp32s3"], CAPS["esp32c3"]
    assert (esp32["pwm"]["channels"], esp32["pwm"]["timers"], esp32["counter"]["units"], esp32["timer"]["units"]) == (8, 4, 8, 4)
    assert esp32["adc"]["channels"] == [8, 10] and esp32["adc"]["wifi_conflict_units"] == [2]
    assert (esp32["dac"]["channels"], CAPS["esp32s2"]["dac"]["channels"], s3["dac"]["channels"]) == (2, 2, 0)
    assert c3["counter"]["units"] == 0 and c3["pwm"]["channels"] == 6
    f411 = CAPS["stm32f411re"]
    assert [t["num"] for t in f411["timers"]] == [1, 2, 3, 4, 5, 9, 10, 11]   # no TIM6/7 on F411
    assert f411["dac"]["channels"] == 0 and f411["adc"]["channels"] == [16]
    assert CAPS["stm32f411ce"]["adc"]["channels"] == [10]                     # 48-pin package


def test_stm32_backend_matches_the_f411_timers():
    src = STM32.read_text()
    timers = {t["num"]: t for t in CAPS["stm32f411re"]["timers"]}
    m = re.search(r"bool tim_32bit\(uint8_t n\) \{ return (.*?); \}", src)
    assert {int(x) for x in re.findall(r"n == (\d+)", m.group(1))} == {n for n, t in timers.items() if t["bits"] == 32}
    pwm, counter, encoder, timer = orders(src)
    for o in (pwm, counter, encoder, timer):
        assert set(o) <= set(timers) and len(o) == len(set(o))
    assert set(pwm) == {n for n, t in timers.items() if t["channels"]}                 # every timer with outputs
    assert all(timers[n]["channels"] >= 2 for n in counter)                              # slave mode: CH1/CH2 inputs
    assert all(timers[n]["channels"] >= 2 and timers[n]["block"] != "TIM_2CH" for n in encoder)   # encoder mode
    assert len(counter) == CAPS["stm32f411re"]["counter"]["units"]
    handlers = {int(n) for n in re.findall(r"void TIM(?:\d+_\w+_)?TIM(\d+)_IRQHandler|void TIM(\d+)_IRQHandler", src) for n in n if n}
    assert set(timer) <= handlers                                                         # each has its interrupt


def test_espidf_slot_arrays_hold_the_largest_chip():
    src = ESPIDF.read_text()
    pcnt = int(re.search(r"pcnt_unit_handle_t g_pcnt\[(\d+)\]", src).group(1))
    gpt = int(re.search(r"TimerSlot g_timers\[(\d+)\]", src).group(1))
    esp = [c for c in CAPS.values() if c["family"] == "esp32"]
    assert pcnt >= max(c["counter"]["units"] for c in esp)
    assert gpt >= max(c["timer"]["units"] for c in esp)


def test_dac_message_names_the_chips_the_table_has():
    header = re.sub(r'"\s+"', "", (ROOT / "src" / "verino.h").read_text())   # join adjacent string literals
    msg = re.search(r"vr::AnalogOut: this chip has no DAC \((.*?)\)", header).group(1)
    with_dac = sorted(c["chip"] for c in CAPS.values() if c["dac"]["channels"])
    assert with_dac == ["esp32", "esp32s2"]
    assert "ESP32 and ESP32-S2 have one" in msg
    for chip in ("ESP32-S3", "C3", "C6"):
        assert chip in msg


@pytest.mark.parametrize("expr,unit,want", [("(2U)", 0, 2), ("((PERIPH_NUM==0)? 8: 10)", 0, 8),
                                           ("((PERIPH_NUM==0)? 8: 10)", 1, 10), ("(10)", 1, 10)])
def test_soc_caps_expressions(expr, unit, want):
    assert update_caps.c_int(expr, PERIPH_NUM=unit) == want


def test_tables_are_up_to_date_with_esp_idf():
    idf = Path.home() / ".platformio" / "packages" / "framework-espidf"
    if not (idf / "components" / "soc" / "esp32" / "include" / "soc" / "soc_caps.h").is_file():
        pytest.skip("ESP-IDF not installed")
    assert update_caps.main(["--idf", str(idf), "--check"]) == 0
