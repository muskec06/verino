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
    g0 = {int(n) for n in re.findall(r"\{(\d+), 1\},", (STM32.parent / "stm32_af_g071.h").read_text().split("kTimBus")[1])}
    pwm, counter, encoder, timer = orders(src)
    for o in (pwm, counter, encoder, timer):   # the lists serve every stand-alone chip: missing timers are skipped
        assert set(o) <= set(timers) | g0 and len(o) == len(set(o))
    pwm, counter, encoder, timer = ([n for n in o if n in timers] for o in (pwm, counter, encoder, timer))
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


def dma_table(name: str) -> list[tuple[int, ...]]:
    text = (ROOT / "src" / "backends" / "stm32_af_f411.h").read_text()
    body = re.search(rf"constexpr DmaRoute {name}\[\] = \{{(.*?)\n\}};", text, re.S).group(1)
    return [tuple(int(x) for x in m) for m in re.findall(r"\{(\d+), (\d+), (\d+), (\d+), (\d+), (\d+)\}", body)]


def take(routes, owner, num, d):
    """Python copy of dma_take() in stm32cube.cpp: the stream it already has, else the free candidate
    that the fewest routes of the table share."""
    me = (num, d)
    best, best_load = None, 1000
    for r in routes:
        if r[1] != num or r[2] != d:
            continue
        key = (r[3], r[4])
        if owner.get(key) == me:
            return r
        if key in owner:
            continue
        load = sum(1 for q in routes if (q[3], q[4]) == key)
        if load < best_load:
            best, best_load = r, load
    if best:
        owner[(best[3], best[4])] = me
    return best


def test_spi_dma_routes_of_the_f411():
    spi = dma_table("kDmaSpi")
    rows = {(n, d, ctl, st, req) for _, n, d, ctl, st, req in spi}
    # RM0383 tables 27/28 (DMA1/DMA2 request mapping): SPI1 RX DMA2 S0/S2 ch3, TX S3/S5 ch3; SPI2 RX DMA1 S3 ch0, TX S4 ch0.
    assert {(1, 0, 2, 0, 3), (1, 0, 2, 2, 3), (1, 1, 2, 3, 3), (1, 1, 2, 5, 3), (2, 0, 1, 3, 0), (2, 1, 1, 4, 0)} <= rows
    owner = {}
    for n in range(1, CAPS["stm32f411re"]["spi"]["count"] + 1):
        rx, tx = take(spi, owner, n, 0), take(spi, owner, n, 1)
        assert rx and tx and (rx[3], rx[4]) != (tx[3], tx[4]), f"SPI{n}"
    first = dict(owner)
    assert take(spi, owner, 1, 0)[3:5] == next(k for k, v in first.items() if v == (1, 0))   # kept, not taken again
    assert owner == first
    assert all(len(dma_table(t)) for t in ("kDmaI2c", "kDmaSpi", "kDmaUart", "kDmaAdc"))


def test_uart_receive_routes_fit_beside_spi():
    uart, spi = dma_table("kDmaUart"), dma_table("kDmaSpi")
    rx_ports = {r[1] for r in uart if r[2] == 0}
    assert rx_ports == {1, 2, 6}                     # every USART of the F411 can receive by DMA
    # One owner map for every kind, as g_dma_owner in the backend: SPI1..3 take their streams first,
    # then the three USART receivers must still find one each. Owners carry the kind, like the C++ key.
    owner = {}
    for n in (1, 2, 3):
        for d in (0, 1):
            r = take(spi, owner, n, d)
            assert r, f"SPI{n}"
            owner[(r[3], r[4])] = ("spi", n, d)
    for n in (1, 2, 6):
        r = take(uart, owner, n, 0)
        assert r, f"USART{n} RX: no free stream"
        owner[(r[3], r[4])] = ("uart", n, 0)
    assert len(owner) == 9 and len(set(owner.values())) == 9


def test_adc1_stream_route_and_trigger_timers():
    adc = dma_table("kDmaAdc")
    assert {(r[3], r[4], r[5]) for r in adc if r[1] == 1} == {(2, 0, 0), (2, 4, 0)}   # RM0383: ADC1 on DMA2 S0/S4 ch0
    src = STM32.read_text()
    timers = {t["num"] for t in CAPS["stm32f411re"]["timers"]}
    # ADC1 regular trigger: TIM3 TRGO is EXTSEL 8, TIM2 TRGO is EXTSEL 6 (RM0383, ADC_CR2).
    assert "tim_take(3) ? 3 : tim_take(2) ? 2 : 0" in src and "t == 3 ? 8 : 6" in src and {2, 3} <= timers
