"""Verino nRF52 pin solver, called by tools/pins.py for boards with an nrf52 chip.

Every digital signal can go to every pin (PSEL registers), so the rules are few:
- Candidate pins: the board's header (chipdata/boards/<board>.yaml), minus `taken`; an on-board LED or button only when a
  device asks for its pin.
- adc: AIN0..7 are P0.02..P0.05 and P0.28..P0.31 (nRF52840 Product Specification v1.1, pin assignments).
- pwm: PWM0..3 with four pins each; the pins of one unit share a frequency (as vr::Pwm::begin() in src/backends/nrf52.cpp).
- input_irq: the backend has eight GPIOTE channels, so at most eight; a counter takes one of them and one of four TIMERs.
- encoder_a / encoder_b, grouped by `bus`: one QDEC, so one encoder.
- Pins near the radio (`low_frequency`) are for signals up to 10 kHz: buses and faster PWM get other pins while there are
  any, else a note. Header order breaks ties: same input, same output.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field

AIN = {2: 0, 3: 1, 4: 2, 5: 3, 28: 4, 29: 5, 30: 6, 31: 7}
BUS = {"i2c_sda": ("I2C", "SDA"), "i2c_scl": ("I2C", "SCL"), "spi_clk": ("SPI", "SCK"), "spi_mosi": ("SPI", "MOSI"),
       "spi_miso": ("SPI", "MISO"), "uart_tx": ("UART", "TXD"), "uart_rx": ("UART", "RXD")}
UNIT = {"I2C": "TWIM", "SPI": "SPIM", "UART": "UARTE"}
PLAIN = {"output", "input", "input_pull", "input_irq", "spi_cs"}
ROLES = PLAIN | {"pwm", "adc", "counter", "encoder_a", "encoder_b"} | set(BUS)
PORTS = {"i2c": [0, 1], "spi": [2, 3], "uart": [1]}


def pin_id(name: str) -> int:
    m = re.fullmatch(r"P([01])\.(\d{1,2})", str(name).upper())
    if not m or int(m.group(2)) > (31 if m.group(1) == "0" else 15):
        raise SystemExit(f"pins: '{name}' is not an nRF52840 pin name (P0.00..P1.15)")
    return int(m.group(1)) * 32 + int(m.group(2))


def pin_name(n: int) -> str:
    return f"P{n // 32}.{n % 32:02d}"


@dataclass
class Nrf52Board:
    name: str
    chip: str
    header: list[int]
    blocked: dict[int, str]
    onboard: dict[int, str]
    slow: set[int]
    ports: dict[str, list[int]] = field(default_factory=dict)


def load_board(name: str, b: dict) -> Nrf52Board:
    header = [pin_id(str(e).split(":")[-1]) for row in (b.get("header") or {}).values() for e in row
              if re.fullmatch(r"(.*:)?P[01]\.\d\d", str(e))]
    onboard = {pin_id(d["pin"]): f"on-board {d['name']}" for d in b.get("onboard") or []}
    taken = {pin_id(k): str(v) for k, v in (b.get("taken") or {}).items()}
    return Nrf52Board(name, b["chip"], header, {k: v for k, v in taken.items() if k not in onboard}, onboard,
                      {pin_id(p) for p in b.get("low_frequency") or []},
                      {k.upper(): list((b.get("ports") or {}).get(k, v)) for k, v in PORTS.items()})


def solve(board: Nrf52Board, devices: list[dict], Assignment) -> list:
    used: dict[int, str] = {}
    out: dict[int, object] = {}
    ports: dict[tuple[str, str], int] = {}
    free = {k: list(v) for k, v in board.ports.items()}
    units: list[list[int]] = []            # PWM units: [Hz, pins]

    def fixed_of(d: dict) -> int | None:
        g = d.get("gpio", d.get("pin"))
        return None if g is None else pin_id(g) if isinstance(g, str) else int(g)

    def fast(d: dict) -> bool:
        return d["role"] in BUS or d["role"] == "pwm" and int(d.get("hz", 1000)) > 10_000

    for d in devices:
        if d.get("role") not in ROLES:
            raise SystemExit(f"pins: role '{d.get('role')}' for '{d.get('name')}' is not solved on nRF52 boards. "
                             f"Known: {', '.join(sorted(ROLES))}")
        if d["role"] in BUS:
            kind, key = BUS[d["role"]][0], str(d.get("bus", "MAIN")).upper()
            if (kind, key) not in ports:
                if not free[kind]:
                    raise SystemExit(f"pins: no free {kind} port for bus '{key}' on {board.name}")
                ports[(kind, key)] = free[kind].pop(0)
    if (irqs := sum(d["role"] in ("input_irq", "counter") for d in devices)) > 8:
        raise SystemExit(f"pins: {irqs} interrupt inputs and counters, and the nRF52840 has 8 GPIOTE channels")
    if (counters := sum(d["role"] == "counter" for d in devices)) > 4:
        raise SystemExit(f"pins: {counters} counters, and the nRF52840 has 4 TIMERs for them")
    encoders: dict[str, list[str]] = {}
    for d in devices:
        if d["role"].startswith("encoder_"):
            encoders.setdefault(str(d.get("bus", "MAIN")).upper(), []).append(d["role"][-1])
    for key, parts in encoders.items():
        if sorted(parts) != ["a", "b"]:
            raise SystemExit(f"pins: encoder '{key}' needs one encoder_a and one encoder_b pin")
    if len(encoders) > 1:
        raise SystemExit(f"pins: {len(encoders)} encoders, and the nRF52840 has one quadrature decoder (QDEC)")

    # Locked pins first, then ADC (few pins), fast signals, the rest; brief order inside each group.
    def rank(i: int):
        d = devices[i]
        return fixed_of(d) is None, d["role"] != "adc", not fast(d), i

    for i in sorted(range(len(devices)), key=rank):
        d = devices[i]
        name, role, n = d["name"], d["role"], fixed_of(d)
        if n is not None:
            why = f"already {used[n]}" if n in used else board.blocked.get(n) or \
                (None if n in board.header or n in board.onboard else f"not on the {board.name} header") or \
                ("no ADC input there" if role == "adc" and n not in AIN else None)
            if why:
                raise SystemExit(f"pins: '{name}' is locked to {pin_name(n)}, which is not usable for {role}: {why}")
        else:
            cands = [p for p in board.header if p not in used and p not in board.blocked and p not in board.onboard
                     and (role != "adc" or p in AIN)]
            if not cands:
                raise SystemExit(f"pins: no free pin for '{name}' ({role}) on {board.name}")
            # a fast signal keeps off the radio's pins, a slow one leaves the others free; ADC inputs last
            n = min(cands, key=lambda p: (role != "adc" and (p in board.slow) == fast(d), role != "adc" and p in AIN))
        used[n] = name
        a = Assignment(name, role, n, {"adc": f"AIN{AIN.get(n)}", "pwm": "PWM"}.get(role, role.upper()))
        if role in BUS:
            kind, part = BUS[role]
            a.bus = str(d.get("bus", "MAIN")).upper()
            a.port = ports[(kind, a.bus)]
            a.function = f"{UNIT[kind]}{a.port}_{part}"
        elif role == "pwm":
            hz = int(d.get("hz", 1000))
            unit = next((k for k, u in enumerate(units) if u[0] == hz and u[1] < 4), None)
            if unit is None:
                if len(units) == 4:
                    raise SystemExit(f"pins: no PWM unit left for '{name}' ({hz} Hz): four units, four pins of one "
                                     "frequency each")
                unit = len(units)
                units.append([hz, 0])
            units[unit][1] += 1
            a.function, a.detail = f"PWM{unit}_OUT{units[unit][1] - 1}", f"{hz} Hz"
        if n in board.onboard:
            a.notes.append(f"{pin_name(n)} is the {board.onboard[n]}")
        if n in board.slow and fast(d):
            a.notes.append(f"{pin_name(n)} is near the radio: signals above 10 kHz there disturb BLE (Product Specification, "
                           "pin assignments)")
        out[i] = a
    return [out[i] for i in range(len(devices))]
