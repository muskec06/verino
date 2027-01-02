"""Verino SAM D21 pin solver, called by tools/pins.py for boards with a SAM D21.

- Candidate pins: the board's header (chipdata/boards/<board>.yaml), minus `taken`; an on-board LED only when a device asks for its pin.
- What a pin can carry comes from Microchip's header (tools/update_samd21_pins.py reads it for the backend too).
- A SERCOM is one bus of any kind: units in the order of the board's `ports`, and the cheapest pins win. The pads follow the backend: UART TX on pad 0
  or 2, RX on another one; I2C SDA on pad 0, SCL on pad 1, only on the eight pins made for it; SPI SCK on pad 1 or 3.
- adc: the ADC's 20 inputs. dac: PA2. pwm: TCC0 (four channels), TCC1 and TCC2 (two); a unit has one frequency, a channel one pin.
- Each interrupt line of the EIC belongs to one pin (input_irq, counter, encoder); PA8 has none. Four counters and two encoders at most.
- Plain signals take the pins that others need least. Header order breaks ties: same input, same output.
"""
from __future__ import annotations

import importlib.util
import re
from dataclasses import dataclass, field
from itertools import product
from pathlib import Path

BUS = {"i2c_sda": "I2C", "i2c_scl": "I2C", "spi_clk": "SPI", "spi_mosi": "SPI", "spi_miso": "SPI", "uart_tx": "UART", "uart_rx": "UART"}
IRQ = {"input_irq", "counter", "encoder_a", "encoder_b"}
ROLES = {"output", "input", "input_pull", "spi_cs", "pwm", "adc", "dac"} | IRQ | set(BUS)
I2C_PINS = ("PA8", "PA9", "PA12", "PA13", "PA16", "PA17", "PA22", "PA23")   # data sheet table 6-1, note on the I2C pins: only these in the 48-pin chip
CHANNELS = (4, 2, 2)                                                        # of TCC0..2


def pin_id(name: str) -> int:
    m = re.fullmatch(r"P([AB])(\d{1,2})", str(name).upper())
    if not m or int(m.group(2)) > 31:
        raise SystemExit(f"pins: '{name}' is not a SAM D21 pin name (PA0..PB31)")
    return "AB".index(m.group(1)) * 32 + int(m.group(2))


def pin_name(n: int) -> str:
    return f"P{'AB'[n // 32]}{n % 32}"


@dataclass
class Samd21Board:
    name: str
    chip: str
    header: list[int]
    blocked: dict[int, str]
    onboard: dict[int, str]
    signals: dict[int, list[str]]
    ports: dict[str, list[int]] = field(default_factory=dict)
    usual: dict[str, list[int]] = field(default_factory=dict)


def _signals() -> dict[int, list[str]]:
    spec = importlib.util.spec_from_file_location("verino_update_samd21_pins", Path(__file__).with_name("update_samd21_pins.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    out: dict[int, list[str]] = {}
    for port, pin, signal, _ in mod.functions(mod.SOURCE.read_text(encoding="latin-1")):
        out.setdefault("AB".index(port) * 32 + pin, []).append(signal)
    return out


def load_board(name: str, b: dict) -> Samd21Board:
    header = [pin_id(str(e).split(":")[-1]) for row in (b.get("header") or {}).values() for e in row if re.fullmatch(r"(.*:)?P[AB]\d{1,2}", str(e))]
    onboard = {pin_id(d["pin"]): f"on-board {d['name']}" for d in b.get("onboard") or []}
    taken = {pin_id(k): str(v) for k, v in (b.get("taken") or {}).items()}
    return Samd21Board(name, b["chip"], header, {k: v for k, v in taken.items() if k not in onboard}, onboard, _signals(),
                       {k.upper(): list(v) for k, v in (b.get("ports") or {}).items()},
                       {k.upper(): [pin_id(p) for p in v] for k, v in (b.get("usual") or {}).items()})


def pads_fit(kind: str, pad: dict[str, int]) -> bool:
    """{role: pad} as src/backends/samd21.cpp takes them (Uart, I2c, Spi)."""
    if kind == "I2C":
        return pad.get("i2c_sda", 0) == 0 and pad.get("i2c_scl", 1) == 1
    if len(set(pad.values())) < len(pad):
        return False
    if kind == "UART":
        return pad.get("uart_tx", 0) in (0, 2)
    sck = pad.get("spi_clk", 1)
    return sck in (1, 3) and pad.get("spi_mosi", 0) in ((0, 3) if sck == 1 else (0, 2))


def solve(board: Samd21Board, devices: list[dict], Assignment) -> list:
    usual = dict(zip(BUS, sum((board.usual.get(k) or [-1] * n for k, n in (('I2C', 2), ('SPI', 3), ('UART', 2))), [])))   # role -> the pin that the board prints for it
    used: dict[int, str] = {}
    out: dict[int, object] = {}
    units: dict[int, str] = {}                # SERCOM -> bus
    lines: dict[int, str] = {}                # interrupt line -> device
    pwm_out: set[tuple[int, int]] = set()     # (TCC, channel)
    pwm_hz: dict[int, int] = {}               # TCC -> Hz

    def fixed_of(d: dict) -> int | None:
        g = d.get("gpio", d.get("pin"))
        return None if g is None else pin_id(g) if isinstance(g, str) else int(g)

    def can(n: int, pattern: str) -> list[re.Match]:
        return [m for s in board.signals.get(n, []) if (m := re.fullmatch(pattern, s))]

    def cost(n: int, role: str = "") -> int:
        if n == usual.get(role) or role == "adc" and n in board.usual.get("ADC", []):
            return -1
        kept = {k for k, v in board.usual.items() if n in v}
        return 4 if "ADC" in kept else 3 if kept else 1 if can(n, r"ADC_AIN\d+") else 0

    def line_of(n: int) -> int | None:
        m = can(n, r"EIC_EXTINT(\d+)")
        return int(m[0][1]) if m else None

    def pwm_of(n: int, hz: int) -> tuple[str, int, int] | None:
        """As the backend chooses: a unit that runs at this rate, else a free one, each in the order of the unit and output."""
        fits = sorted((int(m[1]), int(m[2])) for m in can(n, r"TCC(\d)_WO(\d)"))
        fits = [(u, u_out, u_out % CHANNELS[u]) for u, u_out in fits if (u, u_out % CHANNELS[u]) not in pwm_out]
        hit = next((f for f in fits if pwm_hz.get(f[0]) == hz), None) or next((f for f in fits if f[0] not in pwm_hz), None)
        return (f"TCC{hit[0]}_WO{hit[1]}", hit[0], hit[2]) if hit else None

    def place(i: int, n: int, function: str, detail: str = "") -> object:
        used[n] = devices[i]["name"]
        a = out[i] = Assignment(devices[i]["name"], devices[i]["role"], n, function)
        a.detail = detail
        if n in board.onboard:
            a.notes.append(f"{pin_name(n)} is the {board.onboard[n]}")
        return a

    roles = [d.get("role") for d in devices]
    for d in devices:
        if d.get("role") not in ROLES:
            raise SystemExit(f"pins: role '{d.get('role')}' for '{d.get('name')}' is not solved on SAM D21 boards. Known: {', '.join(sorted(ROLES))}")
    for role, most, what in (("counter", 4, "counters"), ("encoder_a", 2, "encoders")):   # slots in src/backends/soft_counter.h
        if roles.count(role) > most:
            raise SystemExit(f"pins: {roles.count(role)} {what}, and the SAM D21 backend has {most} {what}")
    locked: dict[int, str] = {}
    for d in devices:
        if (n := fixed_of(d)) is None:
            continue
        why = f"already {locked[n]}" if n in locked else board.blocked.get(n) or \
            (None if n in board.header or n in board.onboard else f"not on the {board.name} header") or \
            ("no ADC input there" if d["role"] == "adc" and not can(n, r"ADC_AIN\d+") else None) or \
            ("the DAC is on PA2" if d["role"] == "dac" and n != 2 else None) or \
            ("no PWM output there" if d["role"] == "pwm" and not can(n, r"TCC\d_WO\d") else None) or \
            ("no interrupt line there" if d["role"] in IRQ and line_of(n) is None else None)
        if why:
            raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(n)}, which is not usable for {d['role']}: {why}")
        locked[n] = d["name"]

    def cands(d: dict) -> list[int]:
        n = fixed_of(d)
        return [n] if n is not None else [p for p in board.header if p not in used and p not in locked and p not in board.blocked and p not in board.onboard]

    groups: dict[tuple[str, str], list[int]] = {}
    for i, d in enumerate(devices):
        if d["role"] in BUS:
            groups.setdefault((BUS[d["role"]], str(d.get("bus", "MAIN")).upper()), []).append(i)

    def choices(kind: str, idx: list[int]) -> list[tuple[int, tuple]]:
        found = []
        for port in board.ports.get(kind, []):
            if port in units:
                continue
            options = [[(n, int(m[1])) for n in cands(devices[i]) for m in can(n, rf"SERCOM{port}_PAD(\d)") if kind != "I2C" or pin_name(n) in I2C_PINS] for i in idx]
            found += [(port, tuple(n for n, _ in c)) for c in product(*options)
                      if len({n for n, _ in c}) == len(c) and pads_fit(kind, {devices[i]["role"]: pad for i, (_, pad) in zip(idx, c)})]
        return found

    while groups:
        (kind, bus), idx = min(groups.items(), key=lambda g: len(choices(g[0][0], g[1])))
        found = choices(kind, idx)
        if not found:
            raise SystemExit(f"pins: no free SERCOM on {board.name} has pins for {', '.join(devices[i]['name'] for i in idx)} ({kind} bus '{bus}')")
        port, pick = min(found, key=lambda f: sum(cost(n, devices[i]["role"]) for i, n in zip(idx, f[1])))
        units[port] = bus
        for i, n in zip(idx, pick):
            pad = can(n, rf"SERCOM{port}_PAD(\d)")[0][1]
            a = place(i, n, f"SERCOM{port}_PAD{pad}")
            a.bus, a.port = bus, port
        del groups[(kind, bus)]

    def rank(i: int):   # locked pins first, then the signals with the fewest pins
        return fixed_of(devices[i]) is None, {"dac": 0, "adc": 1, "pwm": 2}.get(devices[i]["role"], 3 if devices[i]["role"] in IRQ else 4), i

    for i in sorted((i for i in range(len(devices)) if i not in out), key=rank):
        d = devices[i]
        role, hz = d["role"], int(d.get("hz", 1000))
        fits = {"adc": lambda n: next((m[0] for m in can(n, r"ADC_AIN\d+")), None), "dac": lambda n: "DAC_VOUT" if n == 2 else None, "pwm": lambda n: pwm_of(n, hz)}.get(
            role, (lambda n: line_of(n) is not None and line_of(n) not in lines) if role in IRQ else lambda n: True)
        ok = [n for n in cands(d) if fits(n)]
        if not ok and role == "pwm":
            raise SystemExit(f"pins: no PWM output left for '{d['name']}' ({hz} Hz) on {board.name}: three units (TCC0 four channels, TCC1 and TCC2 two), each with one frequency")
        if not ok and role in IRQ:
            at = fixed_of(d)
            why = f"{pin_name(at)} shares interrupt line {line_of(at)} with '{lines[line_of(at)]}'" if at is not None else "every free pin's line is taken"
            raise SystemExit(f"pins: no interrupt line left for '{d['name']}' ({role}) on {board.name}: {why}")
        if not ok:
            raise SystemExit(f"pins: no free pin for '{d['name']}' ({role}) on {board.name}")
        n = min(ok, key=lambda p: (cost(p, role), len(can(p, r"TCC\d_WO\d")) if role == "pwm" else 0))
        fn = fits(n)
        place(i, n, fn[0] if role == "pwm" else fn if role in ("adc", "dac") else role.upper(), f"{hz} Hz" if role == "pwm" else "")
        if role == "pwm":
            pwm_out.add(fn[1:])
            pwm_hz[fn[1]] = hz
        if role in IRQ:
            lines[line_of(n)] = d["name"]
    return [out[i] for i in range(len(devices))]
