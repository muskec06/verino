"""SAM D21 pin solver (tools/pins_samd21.py through tools/pins.py): every rule with a case it must refuse."""
import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pins  # noqa: E402


def solve(*devices):
    board = pins.load_board("zero")
    return board, {a.name: a for a in pins.solve(board, list(devices), wifi=False)}


def dev(name, role, **kw):
    return {"name": name, "role": role, **kw}


def names(board, res):
    return {k: pins.pin_name(board, a.gpio) for k, a in res.items()}


I2C = [dev("sda", "i2c_sda"), dev("scl", "i2c_scl")]
SPI = [dev("clk", "spi_clk"), dev("mosi", "spi_mosi"), dev("miso", "spi_miso")]
UART = [dev("tx", "uart_tx"), dev("rx", "uart_rx")]


def test_only_free_header_pins():
    board, res = solve(*[dev(f"o{i}", "output") for i in range(24)])
    got = names(board, res)
    assert len(set(got.values())) == 24 and not {"PA17", "PB22", "PB23", "PA0", "PA24", "PA30"} & set(got.values())
    assert not {got[f"o{i}"] for i in range(10)} & {"PA2", "PB8", "PA22", "PA23", "PB11", "PB10", "PA12", "PA10", "PA11"}   # kept for the analog inputs and the buses
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"o{i}", "output") for i in range(25)])


def test_locked_pins():
    board, res = solve(dev("led", "output", gpio="PA17"), dev("btn", "input_irq", gpio=14))
    assert res["led"].gpio == 17 and "on-board L" in res["led"].notes[0] and names(board, res)["btn"] == "PA14"
    for pin, why in (("PB22", "console"), ("PA13", "not on the"), ("PC0", "not a SAM D21 pin"), ("PA32", "not a SAM D21 pin"), ("PA30", "SWD"), ("PA0", "crystal")):
        with pytest.raises(SystemExit, match=why):
            solve(dev("x", "output", gpio=pin))
    with pytest.raises(SystemExit, match="already a"):
        solve(dev("a", "output", gpio="PA14"), dev("b", "input", gpio="PA14"))
    with pytest.raises(SystemExit, match="not solved on SAM D21"):
        solve(dev("d", "i2s_bclk"))


def test_buses_match_the_arduino_headers():
    board, res = solve(*UART, *I2C, *SPI)
    assert names(board, res) == {"sda": "PA22", "scl": "PA23", "clk": "PB11", "mosi": "PB10", "miso": "PA12", "tx": "PA10", "rx": "PA11"}
    assert [res[n].port for n in ("sda", "clk", "tx")] == [3, 4, 0] and res["mosi"].function == "SERCOM4_PAD2"


def test_a_sercom_is_one_bus():
    _, res = solve(*[dict(d, name=d["name"] + b, bus=b) for b in "AB" for d in UART], *I2C, *SPI)
    assert len({a.port for a in res.values()}) == 4 and {a.port for a in res.values()} <= {0, 1, 2, 3, 4}
    with pytest.raises(SystemExit, match="no free SERCOM"):   # SERCOM5 is the console, five are left
        solve(*[dict(d, name=d["name"] + b, bus=b) for b in "ABCDEF" for d in UART])
    with pytest.raises(SystemExit, match="no free SERCOM"):   # no I2C pad on PA20: the pin type of table 6-1
        solve(dev("sda", "i2c_sda", gpio="PA20"), dev("scl", "i2c_scl"))


def test_pads():
    with pytest.raises(SystemExit, match="no free SERCOM"):   # PA11 and PA19 are pad 3 wherever they go: no transmitter there
        solve(dev("tx", "uart_tx", gpio="PA11"), dev("rx", "uart_rx"))
    with pytest.raises(SystemExit, match="no free SERCOM"):   # SCK on pad 0 or 2 is not possible
        solve(dev("clk", "spi_clk", gpio="PA16"), *SPI[1:])
    fit = __import__("pins_samd21").pads_fit
    assert [(s, m) for s in range(4) for m in range(4) if fit("SPI", {"spi_clk": s, "spi_mosi": m})] == [(1, 0), (1, 3), (3, 0), (3, 2)]   # DOPO 0, 2, 3, 1


def test_adc_and_dac():
    board, res = solve(*[dev(f"o{i}", "output") for i in range(8)], *[dev(f"a{i}", "adc") for i in range(6)])
    got = names(board, res)
    assert [got[f"a{i}"] for i in range(6)] == ["PA2", "PB8", "PB9", "PA4", "PA5", "PB2"] and res["a0"].function == "ADC_AIN0"
    with pytest.raises(SystemExit, match="no ADC input"):
        solve(dev("a", "adc", gpio="PA14"))
    board, res = solve(dev("a", "adc"), dev("d", "dac"))
    assert names(board, res) == {"a": "PB8", "d": "PA2"} and res["d"].function == "DAC_VOUT"
    with pytest.raises(SystemExit, match="DAC is on PA2"):
        solve(dev("d", "dac", gpio="PB8"))


def test_pwm_units_have_one_frequency():
    a, b = dev("a", "pwm", gpio="PA17", hz=50), dev("b", "pwm", gpio="PA16")   # both reach TCC0 and TCC2
    _, res = solve(a, dict(b, hz=50))
    assert (res["a"].function, res["b"].function) == ("TCC0_WO7", "TCC0_WO6")
    _, res = solve(a, dict(b, hz=1000))
    assert (res["a"].function, res["b"].function) == ("TCC0_WO7", "TCC2_WO0")
    with pytest.raises(SystemExit, match="no PWM output left"):
        solve(*[dev(f"p{i}", "pwm", hz=100 * (i + 1)) for i in range(4)])
    _, res = solve(*[dev(f"p{i}", "pwm", hz=100 * (i + 1)) for i in range(3)])
    assert {r.function[:4] for r in res.values()} == {"TCC0", "TCC1", "TCC2"}


def test_interrupt_lines():
    board, res = solve(*[dev(f"i{i}", "input_irq") for i in range(6)], *[dev(f"c{i}", "counter") for i in range(4)], dev("a", "encoder_a"), dev("b", "encoder_b"))
    lines = [next(int(s[10:]) for s in board.signals[a.gpio] if s.startswith("EIC_EXTINT")) for a in res.values()]
    assert len(set(lines)) == 12
    with pytest.raises(SystemExit, match="shares interrupt line 2"):   # PA2 and PA18
        solve(dev("a", "input_irq", gpio="PA2"), dev("b", "input_irq", gpio="PA18"))
    with pytest.raises(SystemExit, match="no interrupt line there"):
        solve(dev("a", "input_irq", gpio="PA8"))
    with pytest.raises(SystemExit, match="5 counters"):
        solve(*[dev(f"c{i}", "counter") for i in range(5)])
    slots = (ROOT / "src/backends/soft_counter.h").read_text()
    assert "g_counter[4]" in slots and "g_encoder[2]" in slots


def test_the_examples_pins_are_ones_the_solver_accepts():
    role = {"UartBus": ("uart_tx", "uart_rx"), "I2cBus": ("i2c_sda", "i2c_scl"), "SpiBus": ("spi_clk", "spi_mosi", "spi_miso")}
    seen = 0
    for f in ROOT.glob("examples/*/boards/zero/pins.h"):
        for bus, args in re.findall(r"vr::(\w+Bus) \w+\{([^}]*)\}", f.read_text()):
            unit, *ids = [int(a) for a in args.split(",")]
            _, res = solve(*[dev(r, r, gpio=n) for r, n in zip(role[bus], ids, strict=True)])
            assert {a.port for a in res.values()} == {unit}, f
            seen += 1
    assert seen >= 5
