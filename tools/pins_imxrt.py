"""Verino i.MX RT pin solver, called by tools/pins.py for boards with a mimxrt chip.

- Candidate pads: the board's header (chipdata/boards/<board>.yaml), minus `taken`; an on-board LED or button only when a
  device asks for its pad.
- What a pad can carry comes from chipdata/nxp/<chip>/pads.yaml (NXP's pin data).
- A bus takes the first free unit of the board's `ports` that has a free pad for each of its signals.
- adc: a pad with an ADC input. pwm: a FlexPWM output; the two outputs (A, B) of one submodule share its frequency, as
  vr::Pwm::begin() in src/backends/mcuxpresso.cpp, and one output drives one pad.
- Plain signals take the pads with the fewest other uses, pads that another part of the board uses too (`also`) last.
  Header order breaks ties: same input, same output.
The backend does not write the pad multiplexer yet (plan C-65): the pads are right, a real board needs that step first.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from itertools import product
from pathlib import Path

import yaml

NXP = Path(__file__).resolve().parent.parent / "chipdata" / "nxp"
BUS = {"i2c_sda": ("I2C", "SDA"), "i2c_scl": ("I2C", "SCL"), "spi_clk": ("SPI", "SCK"), "spi_mosi": ("SPI", "MOSI"),
       "spi_miso": ("SPI", "MISO"), "uart_tx": ("UART", "TX"), "uart_rx": ("UART", "RX")}
SIGNAL = {"MOSI": "SDO", "MISO": "SDI"}   # NXP's names, LPSPI as master
PLAIN = {"output", "input", "input_pull", "input_irq", "spi_cs", "counter", "encoder_a", "encoder_b"}   # the backend counts with pin interrupts
ROLES = PLAIN | {"pwm", "adc"} | set(BUS)


def pin_id(name: str) -> int:
    m = re.fullmatch(r"GPIO([1-5])_IO(\d{1,2})", str(name).upper())
    if not m or int(m.group(2)) > 31:
        raise SystemExit(f"pins: '{name}' is not an i.MX RT pad name (GPIO1_IO00..GPIO5_IO31)")
    return (int(m.group(1)) - 1) * 32 + int(m.group(2))


def pin_name(n: int) -> str:
    return f"GPIO{n // 32 + 1}_IO{n % 32:02d}"


@dataclass
class ImxrtBoard:
    name: str
    chip: str
    header: list[int]
    blocked: dict[int, str]
    onboard: dict[int, str]
    also: dict[int, str]
    pads: dict[int, list[str]]
    ports: dict[str, list[int]] = field(default_factory=dict)


def load_board(name: str, b: dict) -> ImxrtBoard:
    header = [pin_id(str(e).split(":")[-1]) for row in (b.get("header") or {}).values() for e in row
              if re.fullmatch(r"(.*:)?GPIO\d_IO\d\d", str(e))]
    onboard = {pin_id(d["pin"]): f"on-board {d['name']}" for d in b.get("onboard") or []}
    taken = {pin_id(k): str(v) for k, v in (b.get("taken") or {}).items()}
    pads = yaml.safe_load((NXP / b["chip"] / "pads.yaml").read_text())
    return ImxrtBoard(name, b["chip"], list(dict.fromkeys(header)), {k: v for k, v in taken.items() if k not in onboard}, onboard,
                      {pin_id(k): str(v) for k, v in (b.get("also") or {}).items()}, {pin_id(k): v for k, v in pads.items()},
                      {k.upper(): list(v) for k, v in (b.get("ports") or {}).items()})


def solve(board: ImxrtBoard, devices: list[dict], Assignment) -> list:
    used: dict[int, str] = {}
    out: dict[int, object] = {}
    free = {k: list(v) for k, v in board.ports.items()}
    pwm_out: dict[str, str] = {}          # FLEXPWM1_PWMA0 -> device
    pwm_hz: dict[tuple[str, str], int] = {}   # (module, submodule) -> Hz

    def fixed_of(d: dict) -> int | None:
        g = d.get("gpio", d.get("pin"))
        return None if g is None else pin_id(g) if isinstance(g, str) else int(g)

    def can(n: int, pattern: str) -> str | None:
        return next((s for s in board.pads.get(n, []) if re.fullmatch(pattern, s)), None)

    def pwm_of(n: int, hz: int) -> str | None:
        s = can(n, r"FLEXPWM\d_PWM[AB]\d")
        return s if s and s not in pwm_out and pwm_hz.get((s[7], s[-1]), hz) == hz else None

    def place(i: int, n: int, function: str, detail: str = "") -> object:
        d = devices[i]
        used[n] = d["name"]
        a = out[i] = Assignment(d["name"], d["role"], n, function)
        if detail:
            a.detail = detail
        if n in board.onboard:
            a.notes.append(f"{pin_name(n)} is the {board.onboard[n]}")
        if n in board.also:
            a.notes.append(f"{pin_name(n)} is also the board's {board.also[n]}: leave that part unused")
        return a

    for role, most, what in (("counter", 4, "counters"), ("encoder_a", 2, "encoders")):   # slots in src/backends/mcuxpresso.cpp
        if (n := sum(d.get("role") == role for d in devices)) > most:
            raise SystemExit(f"pins: {n} {what}, and the i.MX RT backend has {most} {what}")
    locked: dict[int, str] = {}
    for d in devices:
        if d.get("role") not in ROLES:
            raise SystemExit(f"pins: role '{d.get('role')}' for '{d.get('name')}' is not solved on i.MX RT boards. "
                             f"Known: {', '.join(sorted(ROLES))}")
        if (n := fixed_of(d)) is None:
            continue
        why = f"already {locked[n]}" if n in locked else board.blocked.get(n) or \
            (None if n in board.header or n in board.onboard else f"not on the {board.name} header") or \
            ("no ADC input there" if d["role"] == "adc" and not can(n, r"ADC\d_IN\d+") else None) or \
            ("no PWM output there" if d["role"] == "pwm" and not can(n, r"FLEXPWM\d_PWM[AB]\d") else None)
        if why:
            raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(n)}, which is not usable for {d['role']}: {why}")
        locked[n] = d["name"]

    def cands(d: dict) -> list[int]:
        n = fixed_of(d)
        return [n] if n is not None else [p for p in board.header if p not in used and p not in locked
                                          and p not in board.blocked and p not in board.onboard]

    groups: dict[tuple[str, str], list[int]] = {}
    for i, d in enumerate(devices):
        if d["role"] in BUS:
            groups.setdefault((BUS[d["role"]][0], str(d.get("bus", "MAIN")).upper()), []).append(i)
    # buses with a locked pad first: they have the least choice
    for (kind, bus), idx in sorted(groups.items(), key=lambda g: all(fixed_of(devices[i]) is None for i in g[1])):
        for port in free.get(kind, []):
            fns = [f"LP{kind}{port}_{SIGNAL.get(BUS[devices[i]['role']][1], BUS[devices[i]['role']][1])}" for i in idx]
            options = [[n for n in cands(devices[i]) if can(n, fn)] for i, fn in zip(idx, fns)]
            pick = next((c for c in product(*options) if len(set(c)) == len(c)), None)
            if pick:
                break
        else:
            names = ", ".join(devices[i]["name"] for i in idx)
            raise SystemExit(f"pins: no free {kind} port on {board.name} has pads for {names} (bus '{bus}')")
        free[kind].remove(port)
        for i, n, fn in zip(idx, pick, fns):
            a = place(i, n, fn)
            a.bus, a.port = bus, port

    def rank(i: int):   # locked pads first, then the signals with the fewest pads
        d = devices[i]
        return fixed_of(d) is None, {"pwm": 0, "adc": 1}.get(d["role"], 2), i

    for i in sorted((i for i in range(len(devices)) if i not in out), key=rank):
        d = devices[i]
        role, hz = d["role"], int(d.get("hz", 1000))
        fits = {"adc": lambda n: can(n, r"ADC\d_IN\d+"), "pwm": lambda n: pwm_of(n, hz)}.get(role, lambda n: role.upper())
        ok = [n for n in cands(d) if fits(n)]
        if not ok:
            if role == "pwm":
                raise SystemExit(f"pins: no PWM output left for '{d['name']}' ({hz} Hz) on {board.name}: the two outputs of a "
                                 "FlexPWM submodule share one frequency")
            raise SystemExit(f"pins: no free pin for '{d['name']}' ({role}) on {board.name}")
        n = min(ok, key=lambda p: (p in board.also, len(board.pads.get(p, [])) if role in PLAIN else 0))
        fn = fits(n)
        place(i, n, fn, f"{hz} Hz" if role == "pwm" else "")
        if role == "pwm":
            pwm_out[fn] = d["name"]
            pwm_hz[(fn[7], fn[-1])] = hz
    return [out[i] for i in range(len(devices))]
