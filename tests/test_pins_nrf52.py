"""nRF52 pin solver (tools/pins_nrf52.py through tools/pins.py): every rule with a case it must refuse."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import pins  # noqa: E402


def solve(*devices):
    board = pins.load_board("nrf52840_dk")
    return board, {a.name: a for a in pins.solve(board, list(devices), wifi=False)}


def dev(name, role, **kw):
    return {"name": name, "role": role, **kw}


def test_only_free_header_pins():
    board, res = solve(*[dev(f"o{i}", "output") for i in range(21)])
    names = {pins.pin_name(board, a.gpio) for a in res.values()}
    assert len(names) == 21 and not names & {"P0.06", "P0.08", "P0.13", "P0.11", "P0.18", "P0.20"}
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"o{i}", "output") for i in range(23)])


def test_locked_pins():
    board, res = solve(dev("led", "output", gpio="P0.13"), dev("k", "input", gpio=33))
    assert res["led"].gpio == 13 and "on-board LED1" in res["led"].notes[0] and pins.pin_name(board, res["k"].gpio) == "P1.01"
    for pin, why in (("P0.06", "console"), ("P0.20", "flash"), ("P0.02", "not on the"), ("P1.16", "not an nRF52840 pin"),
                     ("PA0", "not an nRF52840 pin")):
        with pytest.raises(SystemExit, match=why):
            solve(dev("x", "output", gpio=pin))
    with pytest.raises(SystemExit, match="already a"):
        solve(dev("a", "output", gpio="P1.01"), dev("b", "input", gpio="P1.01"))


def test_adc():
    board, res = solve(*[dev(f"a{i}", "adc") for i in range(6)], dev("o", "output"))
    assert [pins.pin_name(board, res[f"a{i}"].gpio) for i in range(6)] == ["P0.03", "P0.04", "P0.28", "P0.29", "P0.30", "P0.31"]
    assert res["a0"].function == "AIN1"
    with pytest.raises(SystemExit, match="no ADC input"):
        solve(dev("a", "adc", gpio="P1.01"))
    with pytest.raises(SystemExit, match="no free pin"):
        solve(*[dev(f"a{i}", "adc") for i in range(7)])


def test_pwm_units():
    _, res = solve(*[dev(f"p{i}", "pwm", hz=1000) for i in range(5)], dev("s", "pwm", hz=50))
    assert [res[n].function for n in ("p0", "p3", "p4", "s")] == ["PWM0_OUT0", "PWM0_OUT3", "PWM1_OUT0", "PWM2_OUT0"]
    with pytest.raises(SystemExit, match="no PWM unit left"):
        solve(*[dev(f"p{i}", "pwm", hz=100 * (i + 1)) for i in range(5)])


def test_buses():
    board, res = solve(dev("sda", "i2c_sda", gpio="P0.26"), dev("scl", "i2c_scl", gpio="P0.27"), dev("clk", "spi_clk"),
                       dev("mosi", "spi_mosi"), dev("miso", "spi_miso"), dev("tx", "uart_tx"), dev("rx", "uart_rx"))
    assert (res["sda"].port, res["clk"].port, res["tx"].port) == (0, 2, 1)
    assert not res["sda"].notes                                   # P0.26 takes fast signals
    assert not res["clk"].notes and "near the radio" in res["rx"].notes[0]   # fast pins first, then with a note
    text = pins.render_pins_h(board, list(res.values()))
    assert "constexpr vr::I2cBus I2C_MAIN{0, 26, 27};" in text and "TWIM0_SDA=P0.26" in text
    with pytest.raises(SystemExit, match="no free UART port"):
        solve(dev("t1", "uart_tx", bus="A"), dev("t2", "uart_tx", bus="B"))


def test_interrupt_inputs_and_unknown_roles():
    solve(*[dev(f"i{i}", "input_irq") for i in range(8)])
    with pytest.raises(SystemExit, match="8 GPIOTE"):
        solve(*[dev(f"i{i}", "input_irq") for i in range(9)])
    with pytest.raises(SystemExit, match="not solved on nRF52"):
        solve(dev("d", "dac"))


def test_counters_and_one_encoder():
    _, res = solve(*[{"name": "tach", "role": "counter"}, {"name": "a", "role": "encoder_a", "bus": "k"}, {"name": "b", "role": "encoder_b", "bus": "k"}])
    assert len({r.gpio for r in res.values()}) == 3
    with pytest.raises(SystemExit, match="4 TIMERs"):
        solve(*[{"name": f"c{i}", "role": "counter"} for i in range(5)])
    with pytest.raises(SystemExit, match="8 GPIOTE"):
        solve(*[{"name": f"c{i}", "role": "counter" if i < 3 else "input_irq"} for i in range(9)])
    with pytest.raises(SystemExit, match="one quadrature decoder"):
        solve(*[{"name": f"{k}{s}", "role": f"encoder_{s}", "bus": k} for k in "xy" for s in "ab"])
    with pytest.raises(SystemExit, match="needs one encoder_a"):
        solve(*[{"name": "a", "role": "encoder_a"}])
