"""STM32 pin solver (tools/pins_stm32.py through tools/pins.py): every rule with a case it must refuse."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import pins  # noqa: E402

BP = "blackpill_f411ce"


def solve(devices):
    board = pins.load_board(BP)
    return board, {a.name: a for a in pins.solve(board, devices, wifi=False)}


def name(board, a):
    return pins.pin_name(board, a.gpio)


def test_never_hands_out_usb_crystal_console_or_onboard_pins():
    board, res = solve([{"name": f"o{i}", "role": "output"} for i in range(24)])
    got = {name(board, a) for a in res.values()}
    assert not got & {"PA11", "PA12", "PC14", "PC15", "PA9", "PA10", "PC13", "PA0"}
    assert len(got) == 24
    with pytest.raises(SystemExit, match="no free pin"):
        solve([{"name": f"o{i}", "role": "output"} for i in range(40)])


def test_counters_and_encoders_get_a_whole_timer():
    enc = [{"name": "a", "role": "encoder_a", "bus": "knob"}, {"name": "b", "role": "encoder_b", "bus": "knob"}]
    board, res = solve([*enc, {"name": "flow", "role": "counter"}, {"name": "led", "role": "pwm"}])
    ta, tb = (res[k].function.split("_") for k in "ab")
    assert ta[0] == tb[0] and (ta[1], tb[1]) == ("CH1", "CH2")            # one timer, A on channel 1, B on channel 2
    used = [res[k].function.split("_")[0] for k in ("a", "flow", "led")]
    assert len(set(used)) == 3 and res["flow"].function.endswith(("CH1", "CH2"))
    with pytest.raises(SystemExit, match="no free timer counts 'x' on PB2"):   # PB2 has no timer channel
        solve([{"name": "x", "role": "counter", "gpio": "PB2"}])
    with pytest.raises(SystemExit, match="needs one encoder_a and one encoder_b"):
        solve(enc[:1])
    with pytest.raises(SystemExit, match="no free timer counts"):
        solve([{"name": f"c{i}", "role": "counter"} for i in range(7)])


def test_locked_pins_are_checked():
    board, res = solve([{"name": "led", "role": "output", "gpio": "PC13"}])
    assert name(board, res["led"]) == "PC13" and any("3 mA" in n for n in res["led"].notes)
    with pytest.raises(SystemExit, match="USB"):
        solve([{"name": "x", "role": "output", "gpio": "PA12"}])
    with pytest.raises(SystemExit, match="console"):
        solve([{"name": "x", "role": "input", "gpio": "PA10"}])
    with pytest.raises(SystemExit, match="already"):
        solve([{"name": "a", "role": "output", "gpio": "PB2"}, {"name": "b", "role": "input", "gpio": "PB2"}])


def test_interrupt_inputs_need_distinct_exti_lines():
    board, res = solve([{"name": "a", "role": "input_irq", "gpio": "PA1"}, {"name": "b", "role": "input_irq"}])
    assert res["b"].gpio % 16 != 1
    with pytest.raises(SystemExit, match="EXTI line 1"):
        solve([{"name": "a", "role": "input_irq", "gpio": "PA1"}, {"name": "b", "role": "input_irq", "gpio": "PB1"}])
    solve([{"name": "a", "role": "input_irq", "gpio": "PA1"}, {"name": "b", "role": "input", "gpio": "PB1"}])


def test_adc_is_on_adc1_the_unit_analogin_uses():
    # PA4 of the G474 is an input of ADC2 only: never handed out, and refused when locked
    board = pins.load_board("nucleo_g474re")
    res = pins.solve(board, [{"name": f"a{i}", "role": "adc"} for i in range(5)], wifi=False)
    assert all(a.function.startswith("ADC1_IN") for a in res) and "PA4" not in {name(board, a) for a in res}
    with pytest.raises(SystemExit, match="no ADC input"):
        pins.solve(board, [{"name": "pot", "role": "adc", "gpio": "PA4"}], wifi=False)


def test_adc_takes_an_adc_input():
    board, res = solve([{"name": "pot", "role": "adc"}])
    assert res["pot"].function.startswith("ADC1_IN")
    with pytest.raises(SystemExit, match="no ADC input"):
        solve([{"name": "pot", "role": "adc", "gpio": "PB12"}])


def test_pwm_follows_the_timer_pwm_begin_takes():
    board, res = solve([{"name": "a", "role": "pwm", "hz": 50, "gpio": "PA1"}, {"name": "b", "role": "pwm", "hz": 50}])
    assert res["a"].function == "TIM2_CH2"   # TIM2 comes first in Pwm::begin()
    # TIM2 runs at 50 Hz: PA2 moves on to TIM5 as Pwm::begin() does, PB3 has no other timer
    board, res = solve([{"name": "a", "role": "pwm", "hz": 50, "gpio": "PA1"}, {"name": "b", "role": "pwm", "hz": 2000, "gpio": "PA2"}])
    assert res["b"].function == "TIM5_CH3"
    with pytest.raises(SystemExit, match="no free timer channel"):
        solve([{"name": "a", "role": "pwm", "hz": 50, "gpio": "PA1"}, {"name": "b", "role": "pwm", "hz": 2000, "gpio": "PB3"}])
    # the same timer channel twice would carry the same duty (PA0 and PA5 are both TIM2 CH1)
    with pytest.raises(SystemExit, match="no free timer channel"):
        solve([{"name": "a", "role": "pwm", "gpio": "PA5"}, {"name": "b", "role": "pwm", "gpio": "PA15"}])
    board, res = solve([{"name": f"p{i}", "role": "pwm", "hz": 1000 * (i + 1)} for i in range(5)])
    timers = [a.function.split("_")[0] for a in res.values()]
    assert len(set(timers)) == 5   # five frequencies, five timers
    with pytest.raises(SystemExit, match="pwm"):
        solve([{"name": "x", "role": "pwm", "gpio": "PB12"}])   # no timer channel on PB12


def test_bus_pins_stay_on_one_instance():
    board, res = solve([{"name": "sda", "role": "i2c_sda", "gpio": "PB7"}, {"name": "scl", "role": "i2c_scl"}])
    assert name(board, res["scl"]) in ("PB6", "PB8") and res["scl"].port == 1
    with pytest.raises(SystemExit, match="not usable for i2c_scl"):
        solve([{"name": "sda", "role": "i2c_sda", "gpio": "PB7"}, {"name": "scl", "role": "i2c_scl", "gpio": "PB10"}])   # I2C2
    with pytest.raises(SystemExit, match="needs both"):
        solve([{"name": "sda", "role": "i2c_sda"}])


def test_pins_h_and_same_input_same_output(tmp_path):
    brief = tmp_path / "verino.yaml"
    brief.write_text("board: blackpill_f411ce\npins:\n  - {name: lamp, role: output}\n"
                     "  - {name: sda, role: i2c_sda, gpio: PB7}\n  - {name: scl, role: i2c_scl, gpio: PB6}\n")
    out1, out2 = tmp_path / "a.h", tmp_path / "b.h"
    pins.main(["solve", str(brief), "--out", str(out1)])
    pins.main(["solve", str(brief), "--out", str(out2)])
    text = out1.read_text()
    assert text == out2.read_text()
    assert "vr::I2cBus I2C_MAIN{1, 23, 22}" in text and "I2C1_SDA=PB7" in text
    with pytest.raises(SystemExit, match="Espressif"):
        pins.main(["solve", str(brief), "--check-yaml", str(tmp_path / "c.yaml")])


def test_unsolved_roles_and_chip_limits_say_so():
    with pytest.raises(SystemExit, match="has none"):   # chipdata/caps: the F411 has no DAC
        solve([{"name": "d", "role": "dac"}])
    with pytest.raises(SystemExit, match="not solved on STM32"):
        solve([{"name": "c", "role": "i2s_bck"}])


def test_af_table_timers_match_the_caps_table():   # D-040: one set of chip facts
    board = pins.load_board(BP)
    caps = {t["num"] for t in board.caps["timers"]}
    assert {r[1] for r in board.af["kTimCh"]} <= caps


def test_f103_pins_of_one_peripheral_share_a_remap():   # AFIO remaps SPI1 as a group: PA5-PA7 or PB3-PB5
    board = pins.load_board("bluepill_f103c8")
    _, res = None, {a.name: a for a in pins.solve(board, [{"name": "clk", "role": "spi_clk", "gpio": "PB3"},
                                                          {"name": "mosi", "role": "spi_mosi"}], wifi=False)}
    assert pins.pin_name(board, res["mosi"].gpio) == "PB5"
    with pytest.raises(SystemExit, match="not usable for spi_mosi"):
        pins.solve(board, [{"name": "clk", "role": "spi_clk", "gpio": "PB3"}, {"name": "mosi", "role": "spi_mosi", "gpio": "PA7"}],
                   wifi=False)


@pytest.mark.parametrize("name", ["nucleo_f401re", "nucleo_f411re", "nucleo_l476rg", "nucleo_f446re", "nucleo_g071rb", "nucleo_l432kc", "nucleo_f767zi", "nucleo_g474re", "nucleo_c071rb", "nucleo_h743zi", "bluepill_f103c8", "blackpill_f401cc"])
def test_more_stm32_boards_solve(name):
    board = pins.load_board(name)
    res = pins.solve(board, [{"name": "sda", "role": "i2c_sda"}, {"name": "scl", "role": "i2c_scl"},
                             {"name": "led", "role": "output"}, {"name": "pot", "role": "adc"},
                             {"name": "servo", "role": "pwm", "hz": 50}], wifi=False)
    got = {pins.pin_name(board, a.gpio) for a in res}
    assert len(got) == 5 and not got & {"PA11", "PA12", "PC14", "PC15"}


def test_nucleo32_console_leaves_a2_free():
    # UM1956: the Nucleo-32 VCP RX is PA15, so PA3 (A2) is a normal header pin there
    board = pins.load_board("nucleo_l432kc")
    res = pins.solve(board, [{"name": f"a{i}", "role": "adc"} for i in range(7)], wifi=False)
    got = {pins.pin_name(board, a.gpio) for a in res}
    assert "PA3" in got and not got & {"PA2", "PA15"}


def test_nucleo32_bridged_pins_are_one_signal():
    # UM1956 SB16/SB18 may tie D5/D4 (PB6/PB7) to A5/A4 (PA6/PA5): taking one leaves the other alone
    board = pins.load_board("nucleo_l432kc")
    res = {a.name: a for a in pins.solve(board, [{"name": "sda", "role": "i2c_sda", "gpio": "PB7"},
                                                 {"name": "scl", "role": "i2c_scl", "gpio": "PB6"},
                                                 {"name": "a", "role": "adc"}, {"name": "b", "role": "adc"},
                                                 {"name": "c", "role": "adc"}, {"name": "d", "role": "adc"},
                                                 {"name": "e", "role": "adc"}], wifi=False)}
    assert not {"PA5", "PA6"} & {pins.pin_name(board, a.gpio) for a in res.values()}
    assert any("bridged to PA5" in n for n in res["sda"].notes)
    with pytest.raises(SystemExit, match="may be bridged to PB7"):
        pins.solve(board, [{"name": "sda", "role": "i2c_sda", "gpio": "PB7"}, {"name": "scl", "role": "i2c_scl", "gpio": "PB6"},
                           {"name": "x", "role": "adc", "gpio": "PA5"}],
                   wifi=False)


def test_morpho_pins_come_after_the_arduino_header():
    # UM1724 Table 32: the morpho connectors carry every pin; the solver uses them only when the header is full
    board = pins.load_board("nucleo_l476rg")
    arduino = {pins.pin_name(board, n) for n in board.header if n not in board.extra}
    few = {pins.pin_name(board, a.gpio) for a in pins.solve(board, [{"name": f"o{i}", "role": "output"} for i in range(4)], wifi=False)}
    assert few <= arduino
    many = {pins.pin_name(board, a.gpio) for a in pins.solve(board, [{"name": f"o{i}", "role": "output"} for i in range(30)], wifi=False)}
    assert len(many) == 30 and many - arduino and not many & {"PA13", "PA14", "PH0", "PH1", "PC14", "PC15", "PA2", "PA3"}
    assert pins.pin_name(board, pins.solve(board, [{"name": "x", "role": "output", "gpio": "PC10"}], wifi=False)[0].gpio) == "PC10"
    with pytest.raises(SystemExit, match="not usable"):   # twin: SWD stays with the ST-LINK
        pins.solve(board, [{"name": "x", "role": "output", "gpio": "PA13"}], wifi=False)
    for name in ("nucleo_f411re", "nucleo_f446re"):   # UM1724 Table 29: CN10 pin 18 is not connected there
        b = pins.load_board(name)
        names = {pins.pin_name(b, n) for n in b.extra}
        assert "PC10" in names and "PB11" not in {pins.pin_name(b, n) for n in b.header}
    g0 = pins.load_board("nucleo_g071rb")   # Zephyr's morpho map: GPIO positions only
    assert pins.pin_name(g0, pins.solve(g0, [{"name": "x", "role": "output", "gpio": "PD0"}], wifi=False)[0].gpio) == "PD0"
    with pytest.raises(SystemExit, match="not usable"):   # twin: the G0's SWCLK/BOOT0 pin stays taken
        pins.solve(g0, [{"name": "x", "role": "output", "gpio": "PA14"}], wifi=False)


def test_shared_pins_come_with_their_note():
    # UM1974: D11 (PA7) is also the Ethernet PHY's RMII CRS_DV while JP6 is fitted
    board = pins.load_board("nucleo_f767zi")
    res = {a.name: a for a in pins.solve(board, [{"name": "clk", "role": "spi_clk"}, {"name": "mosi", "role": "spi_mosi"},
                                                 {"name": "miso", "role": "spi_miso"}], wifi=False)}
    assert pins.pin_name(board, res["mosi"].gpio) == "PA7" and any("JP6" in n for n in res["mosi"].notes)
    leds = {pins.pin_name(board, a.gpio) for a in pins.solve(board, [{"name": f"o{i}", "role": "output"} for i in range(4)], wifi=False)}
    assert "PA7" not in leds   # used last
