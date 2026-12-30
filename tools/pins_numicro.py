"""Verino NuMicro pin solver, called by tools/pins.py for boards with an M031 or M032.

- Candidate pins: the board's header (chipdata/boards/<board>.yaml), minus `taken`; an on-board LED only when a device asks for its pin.
- What a pin can carry comes from Nuvoton's sys.h (tools/update_nuvoton_pins.py reads it for the backend too).
- A bus takes the unit of the board's `ports` whose pins cost least; the bus with the fewest choices goes first (SPI0 has one set of pins).
- adc: ADC0_CH0..15. pwm: PWM0 and PWM1; the even channel and the odd one after it share a counter and so the frequency, and one channel drives
  one pin, as vr::Pwm::begin() in src/backends/numicro.cpp.
- The backend has eight pin interrupts: one for an input_irq or a counter, two for an encoder; four counters and two encoders at most.
- Plain signals take the pins that others need least. Header order breaks ties: same input, same output.
"""
from __future__ import annotations

import importlib.util
import re
from dataclasses import dataclass, field
from itertools import product
from pathlib import Path

BUS = {"i2c_sda": ("I2C", "SDA"), "i2c_scl": ("I2C", "SCL"), "spi_clk": ("SPI", "CLK"), "spi_mosi": ("SPI", "MOSI"),
       "spi_miso": ("SPI", "MISO"), "uart_tx": ("UART", "TXD"), "uart_rx": ("UART", "RXD")}
IRQ = {"input_irq", "counter", "encoder_a", "encoder_b"}
PLAIN = {"output", "input", "input_pull", "spi_cs"} | IRQ
ROLES = PLAIN | {"pwm", "adc"} | set(BUS)
WORTH = ((r"ADC0_CH\d+", 4), (r"SPI0_(CLK|MOSI|MISO)", 3), (r"I2C0_(SDA|SCL)", 2))   # what a pin is kept for


def pin_id(name: str) -> int:
    m = re.fullmatch(r"P([A-H])(\d{1,2})", str(name).upper())
    if not m or int(m.group(2)) > 15:
        raise SystemExit(f"pins: '{name}' is not a NuMicro pin name (PA0..PH15)")
    return "ABCDEFGH".index(m.group(1)) * 16 + int(m.group(2))


def pin_name(n: int) -> str:
    return f"P{'ABCDEFGH'[n // 16]}{n % 16}"


@dataclass
class NumicroBoard:
    name: str
    chip: str
    header: list[int]
    blocked: dict[int, str]
    onboard: dict[int, str]
    signals: dict[int, list[str]]
    ports: dict[str, list[int]] = field(default_factory=dict)


def _signals() -> dict[int, list[str]]:
    spec = importlib.util.spec_from_file_location("verino_update_nuvoton_pins", Path(__file__).with_name("update_nuvoton_pins.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    out: dict[int, list[str]] = {}
    for port, pin, signal, _ in mod.functions(mod.SOURCE.read_text(encoding="latin-1")):
        out.setdefault("ABCDEFGH".index(port) * 16 + pin, []).append(signal)
    return out


def load_board(name: str, b: dict) -> NumicroBoard:
    header = [pin_id(str(e).split(":")[-1]) for row in (b.get("header") or {}).values() for e in row if re.fullmatch(r"(.*:)?P[A-H]\d{1,2}", str(e))]
    onboard = {pin_id(d["pin"]): f"on-board {d['name']}" for d in b.get("onboard") or []}
    taken = {pin_id(k): str(v) for k, v in (b.get("taken") or {}).items()}
    return NumicroBoard(name, b["chip"], header, {k: v for k, v in taken.items() if k not in onboard}, onboard, _signals(),
                        {k.upper(): list(v) for k, v in (b.get("ports") or {}).items()})


def solve(board: NumicroBoard, devices: list[dict], Assignment) -> list:
    used: dict[int, str] = {}
    out: dict[int, object] = {}
    free = {k: list(v) for k, v in board.ports.items()}
    pwm_out: set[str] = set()                 # PWM0_CH1
    pwm_hz: dict[tuple[str, int], int] = {}   # (unit, channel pair) -> Hz

    def fixed_of(d: dict) -> int | None:
        g = d.get("gpio", d.get("pin"))
        return None if g is None else pin_id(g) if isinstance(g, str) else int(g)

    def can(n: int, pattern: str) -> list[str]:
        return [s for s in board.signals.get(n, []) if re.fullmatch(pattern, s)]

    def cost(n: int) -> int:
        return sum(w for pattern, w in WORTH if can(n, pattern))

    def counter_of(s: str) -> tuple[str, int]:
        return s[:4], int(s[-1]) // 2

    def pwm_of(n: int, hz: int) -> str | None:
        """As the backend chooses: a counter that runs at this rate, else a free one, each in the order of the unit and channel."""
        fits = sorted(s for s in can(n, r"PWM\d_CH\d") if s not in pwm_out)
        return next((s for s in fits if pwm_hz.get(counter_of(s)) == hz), None) or next((s for s in fits if counter_of(s) not in pwm_hz), None)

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
            raise SystemExit(f"pins: role '{d.get('role')}' for '{d.get('name')}' is not solved on NuMicro boards. Known: {', '.join(sorted(ROLES))}")
    for role, most, what in (("counter", 4, "counters"), ("encoder_a", 2, "encoders")):   # slots in src/backends/soft_counter.h
        if roles.count(role) > most:
            raise SystemExit(f"pins: {roles.count(role)} {what}, and the NuMicro backend has {most} {what}")
    if (n := sum(r in IRQ for r in roles)) > 8:
        raise SystemExit(f"pins: {n} pins with an interrupt (inputs, counters, encoders), and the NuMicro backend has 8")
    locked: dict[int, str] = {}
    for d in devices:
        if (n := fixed_of(d)) is None:
            continue
        why = f"already {locked[n]}" if n in locked else board.blocked.get(n) or \
            (None if n in board.header or n in board.onboard else f"not on the {board.name} header") or \
            ("no ADC input there" if d["role"] == "adc" and not can(n, r"ADC0_CH\d+") else None) or \
            ("no PWM output there" if d["role"] == "pwm" and not can(n, r"PWM\d_CH\d") else None)
        if why:
            raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(n)}, which is not usable for {d['role']}: {why}")
        locked[n] = d["name"]

    def cands(d: dict) -> list[int]:
        n = fixed_of(d)
        return [n] if n is not None else [p for p in board.header if p not in used and p not in locked and p not in board.blocked and p not in board.onboard]

    groups: dict[tuple[str, str], list[int]] = {}
    for i, d in enumerate(devices):
        if d["role"] in BUS:
            groups.setdefault((BUS[d["role"]][0], str(d.get("bus", "MAIN")).upper()), []).append(i)

    def choices(kind: str, idx: list[int]) -> list[tuple[int, tuple]]:
        found = []
        for port in free.get(kind, []):
            options = [[n for n in cands(devices[i]) if can(n, f"{kind}{port}_{BUS[devices[i]['role']][1]}")] for i in idx]
            found += [(port, c) for c in product(*options) if len(set(c)) == len(c)]
        return found

    while groups:
        (kind, bus), idx = min(groups.items(), key=lambda g: len(choices(g[0][0], g[1])))
        found = choices(kind, idx)
        if not found:
            raise SystemExit(f"pins: no free {kind} port on {board.name} has pins for {', '.join(devices[i]['name'] for i in idx)} (bus '{bus}')")
        # an I2C bus is what the I2C0 pins are kept for
        port, pick = min(found, key=lambda f: sum(cost(n) - (2 if kind == "I2C" and can(n, r"I2C0_(SDA|SCL)") else 0) for n in f[1]))
        free[kind].remove(port)
        for i, n in zip(idx, pick):
            a = place(i, n, f"{kind}{port}_{BUS[devices[i]['role']][1]}")
            a.bus, a.port = bus, port
        del groups[(kind, bus)]

    def rank(i: int):   # locked pins first, then the signals with the fewest pins
        return fixed_of(devices[i]) is None, {"adc": 0, "pwm": 1}.get(devices[i]["role"], 2), i

    for i in sorted((i for i in range(len(devices)) if i not in out), key=rank):
        d = devices[i]
        role, hz = d["role"], int(d.get("hz", 1000))
        fits = {"adc": lambda n: next(iter(can(n, r"ADC0_CH\d+")), None), "pwm": lambda n: pwm_of(n, hz)}.get(role, lambda n: role.upper())
        ok = [n for n in cands(d) if fits(n)]
        if not ok and role == "pwm":
            raise SystemExit(f"pins: no PWM output left for '{d['name']}' ({hz} Hz) on {board.name}: channels 0 and 1, 2 and 3, 4 and 5 of a unit share one frequency")
        if not ok:
            raise SystemExit(f"pins: no free pin for '{d['name']}' ({role}) on {board.name}")
        n = min(ok, key=lambda p: (cost(p), len(can(p, r"PWM\d_CH\d")) if role == "pwm" else 0))
        fn = fits(n)
        place(i, n, fn, f"{hz} Hz" if role == "pwm" else "")
        if role == "pwm":
            pwm_out.add(fn)
            pwm_hz[counter_of(fn)] = hz
    return [out[i] for i in range(len(devices))]
