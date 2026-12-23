"""i.MX RT pin solver (tools/pins_imxrt.py through tools/pins.py): every rule with a case it must refuse."""
import re
import sys
from pathlib import Path

import pytest
import yaml

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pins  # noqa: E402


def solve(*devices):
    board = pins.load_board("mimxrt1064_evk")
    return board, {a.name: a for a in pins.solve(board, list(devices), wifi=False)}


def dev(name, role, **kw):
    return {"name": name, "role": role, **kw}


def names(board, res):
    return {k: pins.pin_name(board, a.gpio) for k, a in res.items()}


SPI = [dev("clk", "spi_clk"), dev("mosi", "spi_mosi"), dev("miso", "spi_miso")]
UART = [dev("tx", "uart_tx"), dev("rx", "uart_rx")]


def test_only_free_header_pins():
    board, res = solve(*[dev(f"o{i}", "output") for i in range(19)])   # 20 pads, one of them the LED's
    got = set(names(board, res).values())
    assert len(got) == 19 and not got & {"GPIO1_IO09", "GPIO1_IO12", "GPIO1_IO13", "GPIO5_IO00"}
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"o{i}", "output") for i in range(20)])


def test_locked_pins():
    board, res = solve(dev("led", "output", gpio="GPIO1_IO09"), dev("sw", "input", gpio=4 * 32))
    assert res["led"].gpio == 9 and "on-board USER_LED" in res["led"].notes[0] and names(board, res)["sw"] == "GPIO5_IO00"
    for pin, why in (("GPIO1_IO12", "console"), ("GPIO1_IO00", "not on the"), ("GPIO6_IO00", "not an i.MX RT pad"),
                     ("PA0", "not an i.MX RT pad")):
        with pytest.raises(SystemExit, match=why):
            solve(dev("x", "output", gpio=pin))
    with pytest.raises(SystemExit, match="already a"):
        solve(dev("a", "output", gpio="GPIO1_IO18"), dev("b", "input", gpio="GPIO1_IO18"))
    with pytest.raises(SystemExit, match="not solved on i.MX RT"):
        solve(dev("d", "dac"))


def test_buses_match_the_arduino_header():
    board, res = solve(dev("sda", "i2c_sda"), dev("scl", "i2c_scl"), *SPI, *UART)
    assert names(board, res) == {"sda": "GPIO1_IO17", "scl": "GPIO1_IO16", "clk": "GPIO3_IO12", "mosi": "GPIO3_IO14",
                                 "miso": "GPIO3_IO15", "tx": "GPIO1_IO22", "rx": "GPIO1_IO23"}
    assert (res["sda"].port, res["clk"].port, res["tx"].port) == (1, 1, 3) and res["mosi"].function == "LPSPI1_SDO"


def test_bus_ports():
    _, res = solve(*[dict(d, name=d["name"] + b, bus=b) for b in "ABCD" for d in UART])
    assert [res["tx" + b].port for b in "ABCD"] == [3, 2, 8, 6]
    with pytest.raises(SystemExit, match="no free UART port"):
        solve(*[dict(d, name=d["name"] + b, bus=b) for b in "ABCDE" for d in UART])
    board, res = solve(dev("tx", "uart_tx", gpio="GPIO1_IO18"), dev("rx", "uart_rx"))   # a locked pad picks the unit
    assert res["rx"].port == 2 and names(board, res)["rx"] == "GPIO1_IO19" and "SD card" in res["rx"].notes[0]
    with pytest.raises(SystemExit, match="no free SPI port"):
        solve(*[dict(d, name=d["name"] + b, bus=b) for b in "AB" for d in SPI])
    with pytest.raises(SystemExit, match="no free I2C port"):
        solve(dev("sda", "i2c_sda", gpio="GPIO1_IO18"), dev("scl", "i2c_scl"))


def test_adc():
    board, res = solve(*[dev(f"a{i}", "adc") for i in range(4)])
    assert list(names(board, res).values()) == ["GPIO1_IO26", "GPIO1_IO27", "GPIO1_IO20", "GPIO1_IO21"]
    with pytest.raises(SystemExit, match="no ADC input"):
        solve(dev("a", "adc", gpio="GPIO3_IO12"))
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"a{i}", "adc") for i in range(12)])


def test_pwm_shares_a_submodule_frequency():
    a, b = dev("a", "pwm", gpio="GPIO1_IO10", hz=50), dev("b", "pwm", gpio="GPIO1_IO11")   # FLEXPWM1 submodule 3, A and B
    _, res = solve(a, dict(b, hz=50))
    assert (res["a"].function, res["b"].function) == ("FLEXPWM1_PWMA3", "FLEXPWM1_PWMB3")
    with pytest.raises(SystemExit, match="share one frequency"):
        solve(a, dict(b, hz=1000))
    with pytest.raises(SystemExit, match="no PWM output there"):
        solve(dev("p", "pwm", gpio="GPIO1_IO18"))
    with pytest.raises(SystemExit, match="no PWM output left"):
        solve(*SPI, *[dev(f"p{i}", "pwm", hz=100 * (i + 1)) for i in range(5)])


def test_pads_shared_with_the_board_come_last():
    _, res = solve(*[dev(f"o{i}", "output") for i in range(16)])
    assert not any(a.notes for a in res.values())
    _, res = solve(*[dev(f"o{i}", "output") for i in range(19)])
    assert sum(bool(a.notes) for a in res.values()) == 3


def test_backend_tables_agree_with_nxp_pin_data():
    """kAdcPads and kPwmPads of the backend against chipdata/nxp, and every such pad of the header is in them."""
    text = (ROOT / "src" / "backends" / "mcuxpresso.cpp").read_text()
    pads = yaml.safe_load((ROOT / "chipdata" / "nxp" / "mimxrt1064" / "pads.yaml").read_text())
    board = pins.load_board("mimxrt1064_evk")
    adc = text[text.index("kAdcPads[] = {"):]
    adc = {eval(io): (int(u), int(c)) for io, u, c in re.findall(r"\{([\d +]+), (\d), +(\d+)\}", adc[:adc.index("};")])}
    pwm = text[text.index("kPwmPads[] = {"):]
    pwm = {(int(g) - 1) * 32 + int(b): (int(m), int(s), int(c))
           for g, b, m, s, c in re.findall(r"\{gp\((\d), (\d+)\), (\d), (\d), (\d)\}", pwm[:pwm.index("};")])}
    assert len(adc) == 18 and len(pwm) == 22
    for n, (unit, ch) in adc.items():
        assert f"ADC{unit}_IN{ch}" in pads[pins.pin_name(board, n)]
    for n, (m, s, c) in pwm.items():
        assert f"FLEXPWM{m}_PWM{'AB'[c]}{s}" in pads[pins.pin_name(board, n)]
    for n in board.header:
        have = " ".join(pads[pins.pin_name(board, n)])
        assert ("ADC" in have) == (n in adc) and ("FLEXPWM" in have) == (n in pwm)
