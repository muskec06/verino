import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pins  # noqa: E402


def solve(board, devices, wifi=True):
    return {a.name: a for a in pins.solve(pins.load_board(board), devices, wifi)}


GREENHOUSE = [
    {"name": "i2c_sda", "role": "i2c_sda"}, {"name": "i2c_scl", "role": "i2c_scl"},
    {"name": "led", "role": "output"}, {"name": "btn", "role": "input_irq"},
    {"name": "soil", "role": "adc"}, {"name": "relay", "role": "output"},
]


@pytest.mark.parametrize("board", ["esp32dev", "esp32-s3-devkitc-1", "esp32-c3-devkitm-1", "esp32-c5-devkitc-1", "esp32-c6-devkitc-1"])
def test_never_uses_module_flash_or_taken_pins(board):
    b = pins.load_board(board)
    used = {a.gpio for a in pins.solve(b, GREENHOUSE, True)}
    assert not used & set(b.blocked)


def test_wroom32_flash_pins_are_blocked():
    # GPIO6-11 are not reserved in the chip data (ESP32-D0WD-V3); the board table must block them.
    assert set(range(6, 12)) <= set(pins.load_board("esp32dev").blocked)


def test_board_defaults_are_preferred():
    r = solve("esp32dev", GREENHOUSE)
    assert (r["i2c_sda"].gpio, r["i2c_scl"].gpio, r["led"].gpio) == (21, 22, 2)
    r = solve("esp32-s3-devkitc-1", GREENHOUSE)
    assert (r["i2c_sda"].gpio, r["i2c_scl"].gpio) == (8, 9)


def test_adc_uses_adc1_when_wifi_is_on():
    for board in ("esp32dev", "esp32-s3-devkitc-1"):
        assert solve(board, GREENHOUSE, wifi=True)["soil"].function.startswith("ADC1")


def test_input_only_pins_are_never_outputs():
    b = pins.load_board("esp32dev")
    outputs = [{"name": f"o{i}", "role": "output"} for i in range(12)]
    for a in pins.solve(b, outputs, True):
        assert b.gpio[a.gpio].get("is_output") is not False


def test_inputs_that_need_a_pull_skip_input_only_pins():
    """ESP32 GPIO34-39 have no internal pull-up or pull-down: eight pulled inputs (a 4x4 keypad's columns and
    more) take other pins, while plain inputs may still use them."""
    pulled = solve("esp32dev", [{"name": f"c{i}", "role": "input_pull"} for i in range(8)])
    assert not {a.gpio for a in pulled.values()} & set(range(34, 40))
    plain = solve("esp32dev", [{"name": f"c{i}", "role": "input"} for i in range(8)])
    assert {a.gpio for a in plain.values()} & set(range(34, 40))

def test_strapping_pin_gets_a_note():
    assert any("strapping" in n for n in solve("esp32dev", GREENHOUSE)["led"].notes)


def test_locked_pin_is_respected_and_bad_lock_fails():
    r = solve("esp32dev", [{"name": "led", "role": "output", "gpio": 4}])
    assert r["led"].gpio == 4
    with pytest.raises(SystemExit):
        solve("esp32dev", [{"name": "led", "role": "output", "gpio": 34}])  # input-only
    with pytest.raises(SystemExit):
        solve("esp32dev", [{"name": "led", "role": "output", "gpio": 6}])   # module flash


def test_output_is_deterministic(tmp_path):
    brief = ROOT / "examples" / "briefs" / "greenhouse-s3.yaml"
    a, b = tmp_path / "a.h", tmp_path / "b.h"
    pins.main(["solve", str(brief), "--out", str(a)])
    pins.main(["solve", str(brief), "--out", str(b)])
    assert a.read_bytes() == b.read_bytes()


def test_pins_h_passes_the_solved_i2c_pins_to_the_bus():
    # The backend takes the pins from the descriptor; a bare bus number would let the
    # firmware use different pins than the solver chose.
    b = pins.load_board("esp32-s3-devkitc-1")
    h = pins.render_pins_h(b, pins.solve(b, GREENHOUSE, True))
    assert "constexpr vr::I2cBus I2C_MAIN{0, 8, 9};" in h


# --- A-06: every rule, and check files the Espressif checker can read -----------------------

def expand(template: str, chip: dict, kind: str) -> set[str]:
    """Expand esp-gpio-tool peripheral templates ({count}, {subname}, {{channel}})."""
    per = chip["peripheral"][kind]
    count, start = per.get("count", 1), per.get("start_cnt", 1 if kind in ("ADC", "TOUCH") else 0)
    names = {template}
    if "{subname}" in template:
        names = {n.replace("{subname}", s) for n in names for s in per.get("subname", [])}
    if "{count}" in template:
        names = {n.replace("{count}", str(i), 1) for n in names for i in range(start, start + count)}
    return {n.replace("{{channel}}", "*").replace("{channel}", "*") for n in names}


def known_signals(chip_name: str) -> set[str]:
    import yaml
    chip = yaml.safe_load((ROOT / "chipdata" / "espressif" / f"{chip_name}.yaml").read_text())
    out = {"INPUT", "OUTPUT"}
    for g in chip["gpio"].values():
        out |= set(g.get("functions", []))
    for kind in ("I2C", "SPI", "UART"):
        for t in chip["peripheral"][kind].get("universal_pins", []) + chip["peripheral"][kind].get("assigned_pins", []):
            out |= expand(t, chip, kind)
    return out


FULL = GREENHOUSE + [
    {"name": "sck", "role": "spi_clk"}, {"name": "mosi", "role": "spi_mosi"}, {"name": "miso", "role": "spi_miso"},
    {"name": "flash_cs", "role": "spi_cs"},
    {"name": "gps_tx", "role": "uart_tx", "bus": "gps"}, {"name": "gps_rx", "role": "uart_rx", "bus": "gps"},
]


@pytest.mark.parametrize("board", ["esp32dev", "esp32-s3-devkitc-1", "esp32-c5-devkitc-1", "esp32-c6-devkitc-1"])
def test_check_file_uses_only_signal_names_the_checker_knows(board):
    b = pins.load_board(board)
    res = pins.solve(b, FULL, True)
    known = known_signals(b.chip)
    for a in res:
        assert a.function, f"{a.name}: empty function would be rejected by espins-cli"
        assert a.function in known, f"{a.name}: {a.function} is not a {b.chip} signal"


def test_spi_and_uart_prefer_io_mux_pins():
    r = solve("esp32dev", FULL)
    assert (r["sck"].function, r["sck"].gpio, r["mosi"].gpio, r["miso"].gpio) == ("VSPICLK", 18, 23, 19)
    assert (r["gps_tx"].function, r["gps_tx"].gpio, r["gps_rx"].gpio) == ("U2TXD", 17, 16)
    r = solve("esp32-s3-devkitc-1", FULL)
    assert (r["sck"].function, r["sck"].gpio, r["mosi"].gpio, r["miso"].gpio) == ("FSPICLK", 12, 11, 13)
    assert (r["gps_tx"].function, r["gps_tx"].gpio, r["gps_rx"].gpio) == ("U1TXD", 17, 18)


def test_pins_h_has_bus_descriptors():
    b = pins.load_board("esp32dev")
    h = pins.render_pins_h(b, pins.solve(b, FULL, True))
    assert "constexpr vr::SpiBus SPI_MAIN{3, 18, 23, 19};" in h
    assert "constexpr vr::UartBus UART_GPS{2, 17, 16};" in h
    assert "constexpr vr::PinId FLASH_CS = " in h          # CS is a plain GPIO
    assert "I2C_MAIN{0, 21, 22}" in h


def test_missing_bus_pin_becomes_kNoPin_and_second_bus_gets_next_port():
    b = pins.load_board("esp32dev")
    devs = [{"name": "tx", "role": "uart_tx", "bus": "log"},
            {"name": "gtx", "role": "uart_tx", "bus": "gps"}, {"name": "grx", "role": "uart_rx", "bus": "gps"}]
    h = pins.render_pins_h(b, pins.solve(b, devs, True))
    assert re.search(r"UartBus UART_LOG\{2, \d+, vr::kNoPin\}", h)
    assert re.search(r"UartBus UART_GPS\{1, \d+, \d+\}", h)
    with pytest.raises(SystemExit):   # three UART buses, two ports
        pins.solve(b, devs + [{"name": "x", "role": "uart_tx", "bus": "third"}], True)


def test_matrix_routed_bus_pin_gets_a_note():
    r = solve("esp32dev", [{"name": "sck", "role": "spi_clk", "gpio": 4}, {"name": "mosi", "role": "spi_mosi"}])
    assert any("GPIO matrix" in n for n in r["sck"].notes)


def test_adc1_comes_before_adc2_on_every_chip():
    for board in ("esp32dev", "esp32-s3-devkitc-1"):
        res = solve(board, [{"name": f"a{i}", "role": "adc"} for i in range(4)], wifi=False)
        assert all(r.function.startswith("ADC1") for r in res.values()), board


def test_adc2_only_without_wifi_and_noted():
    b = pins.load_board("esp32dev")
    adc1 = [g for g, d in b.gpio.items() if any(f.startswith("ADC1") for f in d.get("functions", [])) and g not in b.blocked]
    many = [{"name": f"a{i}", "role": "adc"} for i in range(len(adc1) + 1)]
    with pytest.raises(SystemExit):                 # Wi-Fi on: ADC1 only, one too many
        pins.solve(b, many, True)
    res = {a.name: a for a in pins.solve(b, many, False)}
    last = res[f"a{len(adc1)}"]
    assert last.function.startswith("ADC2") and any("Wi-Fi" in n for n in last.notes)


def test_jtag_and_strapping_pins_come_last():
    b = pins.load_board("esp32dev")
    order = [a.gpio for a in pins.solve(b, [{"name": f"o{i}", "role": "output"} for i in range(6)], True)]
    for n in order:
        assert not b.gpio[n].get("strapping")
        assert not pins.JTAG & set(b.gpio[n].get("functions", []))


def test_input_only_pins_are_used_for_inputs():
    b = pins.load_board("esp32dev")
    # Inputs may take input-only pins (34-39 on ESP32) and leave output pins free.
    r = pins.solve(b, [{"name": "rx", "role": "uart_rx", "gpio": 34}], True)
    assert r[0].gpio == 34


def test_unknown_role_and_board_fail_clearly():
    with pytest.raises(SystemExit, match="unknown role"):
        solve("esp32dev", [{"name": "x", "role": "laser"}])
    with pytest.raises(SystemExit, match="unknown board"):
        pins.load_board("no-such-board")


def test_no_free_pin_fails_clearly():
    b = pins.load_board("esp32dev")
    with pytest.raises(SystemExit, match="no free pin"):
        pins.solve(b, [{"name": f"o{i}", "role": "output"} for i in range(60)], True)


@pytest.mark.parametrize("example", ["weather", "buses", "rtos"])
def test_example_pins_h_is_the_solver_output(example):
    # The ESP32 pins.h of the examples are generated from examples/briefs/<example>-esp32.yaml.
    brief = pins.yaml.safe_load((ROOT / "examples" / "briefs" / f"{example}-esp32.yaml").read_text())
    b = pins.load_board(brief["board"])
    want = pins.render_pins_h(b, pins.solve(b, brief["pins"], bool(brief.get("wifi"))))
    assert (ROOT / "examples" / example / "boards" / "esp32dev" / "pins.h").read_text() == want


def test_incomplete_buses_fail_before_the_checker_sees_them():
    b = pins.load_board("esp32dev")
    with pytest.raises(SystemExit, match="I2C bus 'MAIN' needs"):
        pins.solve(b, [{"name": "sda", "role": "i2c_sda"}], True)
    with pytest.raises(SystemExit, match="SPI bus 'MAIN' needs"):
        pins.solve(b, [{"name": "sck", "role": "spi_clk"}], True)
    pins.solve(b, [{"name": "sck", "role": "spi_clk"}, {"name": "mosi", "role": "spi_mosi"}], True)  # write-only SPI is fine


# --- Capability table (B-07): counts come from chipdata/caps/<chip>.json.

def test_pwm_pins_with_one_frequency_share_an_ledc_timer(tmp_path):
    devs = [{"name": "led", "role": "pwm"}, {"name": "fan", "role": "pwm", "hz": 25000},
            {"name": "dim", "role": "pwm", "hz": 1000}, {"name": "servo", "role": "pwm", "hz": 50}]
    r = solve("esp32dev", devs)
    assert [r[n].detail for n in ("led", "fan", "dim", "servo")] == [
        "1000 Hz, LEDC timer 0", "25000 Hz, LEDC timer 1", "1000 Hz, LEDC timer 0", "50 Hz, LEDC timer 2"]
    assert all(r[n].function == "OUTPUT" for n in r)
    h = pins.render_pins_h(pins.load_board("esp32dev"), list(r.values()))
    assert re.search(r"constexpr vr::PinId SERVO = \d+;\s+// pwm \(50 Hz, LEDC timer 2\)", h)


def test_too_many_pwm_frequencies_or_channels_fail_with_the_chip_limit():
    five = [{"name": f"p{i}", "role": "pwm", "hz": 100 * (i + 1)} for i in range(5)]
    with pytest.raises(SystemExit, match="5 frequencies .* esp32 has 4 LEDC timers"):
        solve("esp32dev", five)
    nine = [{"name": f"p{i}", "role": "pwm"} for i in range(9)]
    with pytest.raises(SystemExit, match="9 pwm pins, but esp32 has 8 LEDC channels"):
        solve("esp32dev", nine)


def test_dac_takes_a_dac_pin_and_fails_on_a_chip_without_one():
    r = solve("esp32dev", [{"name": "wave", "role": "dac"}, {"name": "led", "role": "output"}])
    assert r["wave"].gpio in (25, 26) and r["wave"].function.startswith("DAC_")
    assert r["led"].gpio not in (25, 26)   # DAC pins are kept for analog output
    with pytest.raises(SystemExit, match="esp32s3 has no DAC.*pwm pin with an RC"):
        solve("esp32-s3-devkitc-1", [{"name": "wave", "role": "dac"}])


def test_counters_and_encoders_use_pcnt_units():
    devs = [{"name": "flow", "role": "counter"},
            {"name": "knob_a", "role": "encoder_a", "bus": "knob"}, {"name": "knob_b", "role": "encoder_b", "bus": "knob"}]
    r = solve("esp32-s3-devkitc-1", devs)
    assert {r[n].function for n in r} == {"INPUT"}
    five = [{"name": f"c{i}", "role": "counter"} for i in range(5)]
    with pytest.raises(SystemExit, match="5 counters/encoders, but esp32s3 has 4 PCNT units"):
        solve("esp32-s3-devkitc-1", five)
    assert len(solve("esp32dev", five + [{"name": "c5", "role": "counter"}])) == 6   # ESP32: 8 units
    assert len(solve("esp32-c3-devkitm-1", devs)) == 3   # no PCNT: interrupts count (src/backends/soft_counter.h)
    with pytest.raises(SystemExit, match="esp32c3 has no PCNT.*4 counters and 2 encoders"):
        solve("esp32-c3-devkitm-1", five)


def test_encoder_needs_both_pins():
    with pytest.raises(SystemExit, match="encoder 'MAIN' needs one encoder_a and one encoder_b"):
        solve("esp32dev", [{"name": "a", "role": "encoder_a"}])


def test_adc_wifi_rule_comes_from_the_capability_table():
    b = pins.load_board("esp32dev")
    assert b.caps["adc"]["wifi_conflict_units"] == [2]
    many = [{"name": f"a{i}", "role": "adc"} for i in range(9)]   # ADC1 has 8 channels on ESP32 (6 usable here)
    with pytest.raises(SystemExit, match="no free pin"):
        solve("esp32dev", many, wifi=True)
    r = solve("esp32dev", many, wifi=False)
    assert any(a.function.startswith("ADC2") and "Wi-Fi" in a.notes[-1] for a in r.values())


def test_spi_above_40_mhz_takes_io_mux_pins():
    slow = [{"name": "sck", "role": "spi_clk", "bus": "lcd", "hz": 20_000_000}, {"name": "mosi", "role": "spi_mosi", "bus": "lcd"}]
    fast = [dict(d, hz=80_000_000) for d in slow]
    r = solve("esp32dev", fast)
    b = pins.load_board("esp32dev")
    assert all(r[n].function in b.gpio[r[n].gpio]["functions"] for n in ("sck", "mosi"))   # IO_MUX functions
    assert all("GPIO matrix" not in " ".join(r[n].notes) for n in ("sck", "mosi"))
    locked = [dict(fast[0], gpio=4), fast[1]]   # GPIO4 is not an SPI IO_MUX pin
    with pytest.raises(SystemExit, match="not usable for spi_clk"):
        solve("esp32dev", locked)
    assert solve("esp32dev", [dict(slow[0], gpio=4), slow[1]])["sck"].gpio == 4   # 20 MHz: any pin


def test_sim_board_for_simora(tmp_path):
    import yaml
    brief = {"project": "wx", "board": "esp32dev",
             "devices": [{"name": "env", "driver": "bme280", "bus": "i2c", "address": 0x76},
                         {"name": "adc", "driver": "mcp3008", "bus": "spi"}],
             "pins": [{"name": "i2c_sda", "role": "i2c_sda"}, {"name": "i2c_scl", "role": "i2c_scl"}]}
    f = tmp_path / "verino.yaml"
    f.write_text(yaml.safe_dump(brief))
    assert pins.main(["sim-board", str(f), "--out", str(tmp_path / "sim" / "board.yaml")]) == 0
    text = (tmp_path / "sim" / "board.yaml").read_text()
    b = yaml.safe_load(text)
    assert b["engine"] == "qemu" and b["machine"] == "esp32"
    assert b["parts"] == [{"name": "env", "model": "bme280", "bus": "i2c0", "address": 0x76}]
    assert "not wired: adc (spi)" in text
    brief["board"] = "esp32-c6-devkitc-1"   # twin: a chip Simora does not run
    f.write_text(yaml.safe_dump(brief))
    with pytest.raises(SystemExit, match="simulates esp32"):
        pins.main(["sim-board", str(f), "--out", str(tmp_path / "x.yaml")])


@pytest.mark.parametrize("module, off_pads, reserved", [
    ("esp32-c3-mini-1", {11}, {12, 17}),               # GPIO11 is not on a pad; in-package flash
    ("esp32-c3-wroom-02", {11, 12, 17}, set()),       # the module's flash uses the chip's SPI pins
    ("esp32-s3-wroom-1-n8r8", {26, 32}, {35, 37}),    # flash pins not on pads; octal PSRAM on IO35..37
    ("esp32-s3-wroom-1-n8", {26, 32}, set()),         # no PSRAM
    ("esp32-s3-wroom-1-n8r2", {26, 32}, set()),       # quad PSRAM
])
def test_modules_only_hand_out_their_pads(module, off_pads, reserved):
    board = pins.load_board(module)
    for n in off_pads | reserved:
        assert n in board.blocked
    res = pins.solve(board, [{"name": f"o{i}", "role": "output"} for i in range(6)], wifi=False)
    assert not {a.gpio for a in res} & set(board.blocked)
    with pytest.raises(SystemExit, match="not usable"):
        pins.solve(board, [{"name": "x", "role": "output", "gpio": min(off_pads)}], wifi=False)


@pytest.mark.parametrize("module", ["esp32-s3-wroom-1-n8", "esp32-s3-wroom-1-n8r2"])
def test_wroom1_without_octal_psram_hands_out_io35_to_37(module):
    board = pins.load_board(module)
    res = pins.solve(board, [{"name": f"p{n}", "role": "output", "gpio": n} for n in (35, 36, 37)], wifi=False)
    assert {a.gpio for a in res} == {35, 36, 37}
    with pytest.raises(SystemExit, match="not usable"):   # twin: the octal PSRAM module refuses them
        pins.solve(pins.load_board("esp32-s3-wroom-1-n8r8"), [{"name": "p", "role": "output", "gpio": 35}], wifi=False)


@pytest.mark.parametrize("board_name, outside", [("seeed_xiao_esp32c3", 0), ("seeed_xiao_esp32s3", 27)])
def test_xiao_boards_only_hand_out_labelled_pins(board_name, outside):
    import yaml
    board = pins.load_board(board_name)
    labelled = set(yaml.safe_load((pins.CHIPDATA / "boards" / f"{board_name}.yaml").read_text())["labels"].values())
    res = pins.solve(board, [{"name": f"o{i}", "role": "output"} for i in range(5)], wifi=False)
    assert {a.gpio for a in res} <= labelled
    with pytest.raises(SystemExit, match="not usable"):   # twin: a GPIO that has no pin on the board
        pins.solve(board, [{"name": "x", "role": "output", "gpio": outside}], wifi=False)


def test_ext_ram_follows_the_board_psram():
    import yaml
    from pins import check_ext_ram, load_board, render_pins_h, render_sim_board
    n8r8, n8r2, c3 = (load_board(b) for b in ("esp32-s3-wroom-1-n8r8", "esp32-s3-wroom-1-n8r2", "esp32-c3-devkitm-1"))
    good_oct = "CONFIG_SPIRAM=y\nCONFIG_SPIRAM_MODE_OCT=y\nCONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y\n"
    assert check_ext_ram(n8r8, good_oct) == []
    assert check_ext_ram(n8r2, good_oct) == ["esp32-s3-wroom-1-n8r2 has 2 MB quad PSRAM: remove CONFIG_SPIRAM_MODE_OCT=y"]
    assert check_ext_ram(n8r8, "") == [                                   # twin: PSRAM left off
        "esp32-s3-wroom-1-n8r8 has 8 MB octal PSRAM: add CONFIG_SPIRAM=y",
        "esp32-s3-wroom-1-n8r8 has 8 MB octal PSRAM: add CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y",
        "esp32-s3-wroom-1-n8r8 has 8 MB octal PSRAM: add CONFIG_SPIRAM_MODE_OCT=y"]
    assert check_ext_ram(c3, "") == []
    assert "no PSRAM" in check_ext_ram(c3, "CONFIG_SPIRAM=y\n")[0]         # twin: a board without the chip
    assert "constexpr size_t EXT_RAM_BYTES = 8388608;" in render_pins_h(n8r8, [], ext_ram=True)
    assert "constexpr size_t EXT_RAM_BYTES = 0;" in render_pins_h(c3, [], ext_ram=True)
    assert "EXT_RAM_BYTES" not in render_pins_h(n8r8, [])                  # only when the brief asks
    sim = render_sim_board({"project": "x"}, n8r8, [])
    assert "machine: esp32s3" in sim and "psram_mb: 8" in sim and "psram_octal: true" in sim
    sim = render_sim_board({"project": "x"}, c3, [])
    assert "machine: esp32c3" in sim and "psram" not in sim
    assert yaml.safe_load(sim)["parts"] == []   # no devices: an empty list, which Simora's schema wants
