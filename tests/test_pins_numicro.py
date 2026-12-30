"""NuMicro pin solver (tools/pins_numicro.py through tools/pins.py): every rule with a case it must refuse."""
import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pins  # noqa: E402


def solve(*devices):
    board = pins.load_board("numaker_m032se")
    return board, {a.name: a for a in pins.solve(board, list(devices), wifi=False)}


def dev(name, role, **kw):
    return {"name": name, "role": role, **kw}


def names(board, res):
    return {k: pins.pin_name(board, a.gpio) for k, a in res.items()}


I2C = [dev("sda", "i2c_sda"), dev("scl", "i2c_scl")]
SPI = [dev("clk", "spi_clk"), dev("mosi", "spi_mosi"), dev("miso", "spi_miso")]
UART = [dev("tx", "uart_tx"), dev("rx", "uart_rx")]


def test_only_free_header_pins():
    board, res = solve(*[dev(f"o{i}", "output") for i in range(22)])
    assert len(set(names(board, res).values())) == 22 and not {"PB12", "PB13", "PB14", "PF0"} & set(names(board, res).values())
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"o{i}", "output") for i in range(23)])


def test_locked_pins():
    board, res = solve(dev("led", "output", gpio="PB14"), dev("btn", "input_pull", gpio=36))
    assert res["led"].gpio == 30 and "on-board LEDR1" in res["led"].notes[0] and names(board, res)["btn"] == "PC4"
    for pin, why in (("PB12", "console"), ("PC6", "not on the"), ("PI0", "not a NuMicro pin"), ("PA16", "not a NuMicro pin"), ("PF1", "SWD")):
        with pytest.raises(SystemExit, match=why):
            solve(dev("x", "output", gpio=pin))
    with pytest.raises(SystemExit, match="already a"):
        solve(dev("a", "output", gpio="PC4"), dev("b", "input", gpio="PC4"))
    with pytest.raises(SystemExit, match="not solved on NuMicro"):
        solve(dev("d", "dac"))


def test_buses_match_the_arduino_header():
    board, res = solve(*UART, *I2C, *SPI)   # UART first in the brief: it still leaves SPI0's only pins alone
    assert names(board, res) == {"sda": "PC0", "scl": "PC1", "clk": "PA2", "mosi": "PA0", "miso": "PA1", "tx": "PC5", "rx": "PC4"}
    assert [res[n].port for n in ("sda", "clk", "tx")] == [0, 0, 2] and res["mosi"].function == "SPI0_MOSI"


def test_bus_ports():
    _, res = solve(*[dict(d, name=d["name"] + b, bus=b) for b in "AB" for d in UART])
    assert {res["txA"].port, res["txB"].port} == {1, 2}
    _, res = solve(*[dict(d, name=d["name"] + b, bus=b) for b in "AB" for d in I2C])
    assert {res["sdaA"].port, res["sdaB"].port} == {0, 1}
    board, res = solve(dev("tx", "uart_tx", gpio="PB3"), dev("rx", "uart_rx"))   # a locked pin picks the unit
    assert res["rx"].port == 1 and names(board, res)["rx"] in ("PA2", "PB2", "PB6")
    for bus in (UART, SPI):
        with pytest.raises(SystemExit, match="no free (UART|SPI) port"):
            solve(*[dict(d, name=d["name"] + b, bus=b) for b in "ABC" for d in bus])
    with pytest.raises(SystemExit, match="no free I2C port"):
        solve(dev("sda", "i2c_sda", gpio="PC0"), dev("scl", "i2c_scl", gpio="PC5"))   # I2C0 and I2C1


def test_adc():
    board, res = solve(*[dev(f"o{i}", "output") for i in range(8)], *[dev(f"a{i}", "adc") for i in range(8)])
    got = names(board, res)
    assert [got["a0"], got["a1"]] == ["PB7", "PB6"] and res["a0"].function == "ADC0_CH7" and not any(got[f"o{i}"].startswith("PB") for i in range(8))
    with pytest.raises(SystemExit, match="no ADC input"):
        solve(dev("a", "adc", gpio="PC4"))
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"a{i}", "adc") for i in range(9)])


def test_pwm_shares_a_counter():
    a, b = dev("a", "pwm", gpio="PC5", hz=50), dev("b", "pwm", gpio="PC4")   # PWM1 channels 0 and 1
    _, res = solve(a, dict(b, hz=50))
    assert (res["a"].function, res["b"].function) == ("PWM1_CH0", "PWM1_CH1")
    with pytest.raises(SystemExit, match="share one frequency"):
        solve(a, dict(b, hz=1000))
    _, res = solve(*[dev(f"p{i}", "pwm", hz=100 * (i + 1)) for i in range(6)])
    assert len({(r.function[:4], int(r.function[-1]) // 2) for r in res.values()}) == 6
    with pytest.raises(SystemExit, match="no PWM output left"):
        solve(*[dev(f"p{i}", "pwm", hz=100 * (i + 1)) for i in range(7)])
    with pytest.raises(SystemExit, match="no PWM output left"):   # PB4 and PA4 carry the same channel
        solve(dev("a", "pwm", gpio="PB4"), dev("b", "pwm", gpio="PA4"))


def test_interrupts():
    solve(*[dev(f"i{i}", "input_irq") for i in range(4)], *[dev(f"c{i}", "counter") for i in range(2)], dev("a", "encoder_a"), dev("b", "encoder_b"))
    with pytest.raises(SystemExit, match="9 pins with an interrupt"):
        solve(*[dev(f"i{i}", "input_irq") for i in range(9)])
    with pytest.raises(SystemExit, match="5 counters"):
        solve(*[dev(f"c{i}", "counter") for i in range(5)])
    backend, slots = (ROOT / "src/backends/numicro.cpp").read_text(), (ROOT / "src/backends/soft_counter.h").read_text()
    assert "Up to 8 pin interrupts" in backend and "g_counter[4]" in slots and "g_encoder[2]" in slots


def test_the_examples_pins_are_ones_the_solver_accepts():
    role = {"UartBus": ("uart_tx", "uart_rx"), "I2cBus": ("i2c_sda", "i2c_scl"), "SpiBus": ("spi_clk", "spi_mosi", "spi_miso")}
    seen = 0
    for f in ROOT.glob("examples/*/boards/numaker_m032se/pins.h"):
        for bus, args in re.findall(r"vr::(\w+Bus) \w+\{([^}]*)\}", f.read_text()):
            unit, *ids = [int(a) for a in args.split(",")]
            _, res = solve(*[dev(r, r, gpio=n) for r, n in zip(role[bus], ids, strict=True)])
            assert {a.port for a in res.values()} == {unit}, f
            seen += 1
    assert seen >= 5
