"""Verino STM32 pin solver (stand-alone backend boards), called by tools/pins.py for STM32 boards.

Rules, each from data the backend itself uses:
- Candidate pins: the board's header (chipdata/boards/<board>.yaml), minus `taken` (USB, crystals), the on-board
  parts (`onboard`, given only when a device asks for that pin) and the console USART pins (families.json
  log_uart; USART1 PA9/PA10, USART2 PA2/PA3, USART6 PA11/PA12 as in src/backends/stm32cube.cpp).
- What a pin can do comes from the generated AF table src/backends/stm32_af_<family>.h (ST CubeMX data through
  embassy-rs/stm32-data-generated): kAf (I2C, SPI, USART), kAdcIn (ADC inputs), kTimCh (timer channels).
- pwm: the pin's timer is the one vr::Pwm::begin() would take: the first in its order (TIM2, 3, 4, 5, 9, 10, 11,
  14..17, TIM1 last) that has a channel on the pin and is free or already runs at the same frequency. Two pins
  on the same timer channel would carry the same duty, so a channel is given once.
- input_irq: one EXTI line per pin number (PA0 and PB0 share line 0), so interrupt inputs need distinct numbers.
- Plain inputs and outputs take the pin that can do the least (ADC, timer and bus pins stay free), header order
  breaking ties: same input, same output.
- STM32F1 has no per-pin alternate functions: AFIO remaps a peripheral's pins as a group, and the table's af
  column is then the mask of remap values that carry the pin; all pins taken on one peripheral (bus or timer)
  must share a remap value.
- Chip limits come from chipdata/caps/<chip>.json (D-040): a DAC on a chip without one is refused there.
- Bus pins (i2c_*, spi_*, uart_*) of one `bus` sit on one peripheral instance; given pins are checked against the
  AF table, missing ones are picked on the instance of the given ones (or the first instance with all free).
"""
from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHIPDATA = ROOT / "chipdata"
AF_DIR = ROOT / "src" / "backends"

LOG_UART_PINS = {1: ("PA9", "PA10"), 2: ("PA2", "PA3"), 6: ("PA11", "PA12")}   # src/backends/stm32cube.cpp
PWM_ORDER = [2, 3, 4, 5, 9, 10, 11, 14, 15, 16, 17, 1]                         # Pwm::begin() in stm32cube.cpp
COUNT_ORDER = [2, 5, 3, 4, 1, 9]     # Counter::begin() (channel 1 or 2) and Encoder::begin() (A on 1, B on 2; not TIM9) there
KIND = {"I2C": 1, "SPI": 2, "UART": 3}
SLOT = {"i2c_sda": ("I2C", 0), "i2c_scl": ("I2C", 1), "spi_clk": ("SPI", 0), "spi_mosi": ("SPI", 1),
        "spi_miso": ("SPI", 2), "uart_tx": ("UART", 0), "uart_rx": ("UART", 1)}
PLAIN = {"output", "input", "input_pull", "input_irq", "spi_cs"}   # every STM32 GPIO has PUPDR pull-ups
ROLES = PLAIN | {"pwm", "adc", "counter", "encoder_a", "encoder_b"} | set(SLOT)
NAMES = {"I2C": "I2C", "SPI": "SPI", "UART": "USART"}


def pin_id(name: str) -> int:
    m = re.fullmatch(r"P([A-K])(\d{1,2})", str(name).upper())
    if not m or int(m.group(2)) > 15:
        raise SystemExit(f"pins: '{name}' is not an STM32 pin name (PA0..PK15)")
    return (ord(m.group(1)) - ord("A")) * 16 + int(m.group(2))


def pin_name(n: int) -> str:
    return f"P{chr(ord('A') + n // 16)}{n % 16}"


@dataclass
class Stm32Board:
    name: str
    chip: str
    family: str                      # AF table: stm32_af_<family>.h
    header: list[int]                # header pins, header order
    blocked: dict[int, str]          # pin -> why the solver does not hand it out
    onboard: dict[int, str]          # pin -> on-board part (given only on request)
    weak: set[int]                   # pins that may not source current
    joined: dict[int, int] = field(default_factory=dict)   # pin -> pin a solder bridge may tie it to
    extra: set[int] = field(default_factory=set)            # pins only on the morpho connectors: used last
    shared: dict[int, str] = field(default_factory=dict)    # pin -> what else is wired to it (a note; used last)
    af: dict[str, list[tuple[int, int, int, int, int]]] = field(default_factory=dict)   # table -> (kind, num, slot, pin, af)
    caps: dict = field(default_factory=dict)                                        # chipdata/caps/<chip>.json


def af_family(chip: str) -> str:
    lines = json.loads((CHIPDATA / "families.json").read_text())["stm32"]["standalone"]
    m = re.fullmatch(r"stm32([a-z]\d)(\d\d)([a-z])([a-z0-9])", chip.lower())
    if m:
        for key in (f"STM32{m.group(1).upper()}{m.group(2)}x{m.group(4).upper()}", f"STM32{m.group(1).upper()}{m.group(2)}xx"):
            if key in lines:
                return lines[key]["af"]
        same = [k for k in lines if k.startswith(f"STM32{m.group(1).upper()}{m.group(2)}x")]   # F103x8 -> F103xB table
        if same:
            return lines[same[0]]["af"]
    raise SystemExit(f"pins: {chip} has no stand-alone AF table (chipdata/families.json); use CubeMX mode")


def load_af(family: str) -> dict[str, list[tuple[int, int, int, int, int]]]:
    text = (AF_DIR / f"stm32_af_{family}.h").read_text()
    out: dict[str, list[tuple[int, int, int, int, int]]] = {}
    for name, body in re.findall(r"constexpr Af (\w+)\[\] = \{(.*?)\n\};", text, re.S):
        out[name] = [tuple(int(x) for x in row[:5]) for row in
                     (r.split(",") for r in re.findall(r"\{\s*(\d+,\s*\d+,\s*\d+,\s*\d+,\s*\d+)\s*\}", body))
                     if int(row[0]) != 0]
    return out


def load_board(name: str, b: dict) -> Stm32Board:
    family = af_family(b["chip"])
    def stm_pins(rows):
        return [pin_id(str(p).split(":")[-1]) for row in (rows or {}).values() for p in row
                if re.fullmatch(r"P[A-K]\d{1,2}", str(p).split(":")[-1])]
    header = stm_pins(b.get("header"))
    extra = [n for n in dict.fromkeys(stm_pins(b.get("morpho"))) if n not in header]   # ST morpho: after the header
    header += extra
    blocked = {pin_id(p): str(why) for p, why in (b.get("taken") or {}).items()}
    log = json.loads((CHIPDATA / "families.json").read_text())["stm32"]["boards"].get(name, {}).get("log_uart", 1)
    # a board may name its console pins itself: the Nucleo-32 VCP is PA2/PA15, so PA3 stays free as A2
    for p in b.get("console_pins") or LOG_UART_PINS.get(log, ()):
        blocked.setdefault(pin_id(p), f"USART{log} console (vr::log)")
    onboard = {pin_id(d["pin"]): f"on-board {d.get('name', d['part'])}" for d in b.get("onboard") or []}
    cfile = CHIPDATA / "caps" / f"{b['chip']}.json"
    joined = {}
    for a, c in b.get("may_be_joined") or []:   # e.g. Nucleo-32 SB16/SB18: one signal, so one part
        joined[pin_id(a)], joined[pin_id(c)] = pin_id(c), pin_id(a)
    return Stm32Board(name, b["chip"], family, header, blocked, onboard, {pin_id(p) for p in b.get("weak_io") or []},
                      joined, set(extra), {pin_id(p): str(w) for p, w in (b.get("shared") or {}).items()}, load_af(family), json.loads(cfile.read_text()) if cfile.exists() else {})


def _abilities(board: Stm32Board, n: int) -> int:
    return sum(1 for rows in board.af.values() for r in rows if r[3] == n)


def solve(board: Stm32Board, devices: list[dict], Assignment) -> list:
    used: dict[int, str] = {}
    out: dict[int, object] = {}
    exti: dict[int, str] = {}
    timers: dict[int, int] = {}            # timer -> Hz
    channels: set[tuple[int, int]] = set()
    counting: dict[int, str] = {}          # timers that count: whole, no PWM beside it
    f1 = board.family.startswith("f1")
    remap: dict[tuple[int, int], int] = {}   # F1: (kind, peripheral) -> remap values still possible (mask)

    def fits(r) -> bool:   # F1: the pin's remap values meet those of the peripheral's other pins
        return not f1 or bool(r[4] & remap.get((r[0], r[1]), ~0))

    def keep(r):
        if f1:
            remap[(r[0], r[1])] = remap.get((r[0], r[1]), ~0) & r[4]

    def usable(n: int, name: str, fixed: bool) -> str | None:
        if n in used:
            return f"already {used[n]}"
        if board.joined.get(n) in used:
            return f"may be bridged to {pin_name(board.joined[n])} ({used[board.joined[n]]})"
        asked = fixed and n in board.onboard   # the board's own LED or button, asked for by its pin
        if n in board.blocked and not asked:
            return board.blocked[n]
        if n not in board.header and not asked:
            return f"not on the {board.name} header"
        if n in board.onboard and not fixed:
            return board.onboard[n]
        return None

    def take(i: int, d: dict, n: int, function: str, **kw):
        used[n] = d["name"]
        a = Assignment(d["name"], d["role"], n, function, **kw)
        if n in board.weak and d["role"] in ("output", "pwm", "spi_cs"):
            a.notes.append(f"{pin_name(n)} sinks at most 3 mA and must not source current (datasheet)")
        if n in board.onboard:
            a.notes.append(f"{pin_name(n)} is the {board.onboard[n]}")
        if n in board.shared:
            a.notes.append(f"{pin_name(n)}: {board.shared[n]}")
        if n in board.joined:
            a.notes.append(f"{pin_name(n)} may be bridged to {pin_name(board.joined[n])} on the board: leave that pin unused")
        out[i] = a

    def fixed_of(d: dict) -> int | None:
        g = d.get("gpio", d.get("pin"))
        if g is None:
            return None
        return pin_id(g) if isinstance(g, str) else int(g)

    for d in devices:
        if d.get("role") == "dac" and board.caps.get("dac", {}).get("channels") == 0:
            raise SystemExit(f"pins: '{d['name']}' asks for a DAC, and {board.caps.get('chip', board.chip)} has none "
                             f"(chipdata/caps/{board.chip}.json)")
        if d.get("role") not in ROLES:
            raise SystemExit(f"pins: role '{d.get('role')}' for '{d.get('name')}' is not solved on STM32 boards yet. "
                             f"Known: {', '.join(sorted(ROLES))}")
    encoders: dict[str, dict[str, list[int]]] = {}
    for i, d in enumerate(devices):
        if d["role"].startswith("encoder_"):
            encoders.setdefault(str(d.get("bus", "MAIN")).upper(), {}).setdefault(d["role"][-1], []).append(i)
    for bus, parts in encoders.items():
        if len(parts.get("a", [])) != 1 or len(parts.get("b", [])) != 1:
            raise SystemExit(f"pins: encoder '{bus}' needs one encoder_a and one encoder_b pin")

    def count_on(pairs: list, what: str, order: list):
        """Takes one timer for (device index, channels allowed) pairs, in the order that begin() tries them."""
        for t in order:
            if t in counting or t in timers:
                continue
            got = []
            for i, allowed in pairs:
                fixed = fixed_of(devices[i])
                rows = [r for r in board.af["kTimCh"] if r[1] == t and r[2] in allowed and fits(r)
                        and (r[3] == fixed if fixed is not None else r[3] in board.header) and r[3] not in [x[3] for x in got]
                        and not usable(r[3], devices[i]["name"], fixed is not None)]
                if not rows:
                    break
                got.append(min(rows, key=lambda r: (r[3] in board.extra or r[3] in board.shared,
                                                    board.header.index(r[3]) if r[3] in board.header else 999)))
            if len(got) < len(pairs):
                continue
            counting[t] = what
            for (i, _), r in zip(pairs, got, strict=True):
                keep(r)
                take(i, devices[i], r[3], f"TIM{t}_CH{r[2]}", detail=f"TIM{t} counts")
            return
        where = " and ".join(pin_name(f) for i, _ in pairs if (f := fixed_of(devices[i])) is not None)
        raise SystemExit(f"pins: no free timer counts {what}{' on ' + where if where else ''} on {board.name}; "
                         "count edges with input_irq pins instead")

    # Locked pins first, then buses, ADC and PWM (scarce), then the rest; brief order inside each group.
    counts = {"counter", "encoder_a", "encoder_b"}
    rank = lambda i: (fixed_of(devices[i]) is None, devices[i]["role"] not in SLOT, devices[i]["role"] not in counts,   # noqa: E731
                      devices[i]["role"] not in ("adc", "pwm"), i)
    groups: dict[tuple[str, str], int] = {}   # (kind, bus) -> instance
    for i in sorted(range(len(devices)), key=rank):
        d = devices[i]
        role, fixed = d["role"], fixed_of(d)
        if role in counts:
            if i in out:   # the other half of an encoder already placed
                continue
            if role == "counter":
                count_on([(i, (1, 2))], f"'{d['name']}'", COUNT_ORDER)
            else:
                a, b = (encoders[str(d.get("bus", "MAIN")).upper()][k][0] for k in "ab")
                count_on([(a, (1,)), (b, (2,))], f"encoder '{devices[a]['name']}', '{devices[b]['name']}'", [t for t in COUNT_ORDER if t != 9])
        elif role in SLOT:
            kind, slot = SLOT[role]
            key = (kind, str(d.get("bus", "MAIN")).upper())
            rows = [r for r in board.af["kAf"] if r[0] == KIND[kind] and r[2] == slot]
            if key in groups:
                rows = [r for r in rows if r[1] == groups[key]]
            rows = [r for r in rows if fits(r)]
            if fixed is not None:
                why = usable(fixed, d["name"], True)
                hit = [r for r in rows if r[3] == fixed]
                if why or not hit:
                    raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(fixed)}, which is not usable for {role}: "
                                     + (why or f"no {kind} {'instance ' + str(groups[key]) if key in groups else ''} signal there"))
                r = hit[0]
            else:
                free = [r for r in rows if not usable(r[3], d["name"], False)]
                if not free:
                    raise SystemExit(f"pins: no free pin for '{d['name']}' ({role}) on {board.name}")
                r = min(free, key=lambda r: (r[1], r[3] in board.extra or r[3] in board.shared, board.header.index(r[3])))
            groups.setdefault(key, r[1])
            keep(r)
            take(i, d, r[3], f"{NAMES[kind]}{r[1]}_{role.split('_')[1].upper()}", bus=key[1], port=r[1])
        elif role == "adc":
            rows = {r[3]: r for r in board.af["kAdcIn"] if r[1] == 1}   # AnalogIn converts on ADC1 only
            pins = [fixed] if fixed is not None else sorted(rows, key=lambda n: board.header.index(n) if n in board.header else 999)
            for n in pins:
                if n in rows and not usable(n, d["name"], fixed is not None):
                    take(i, d, n, f"ADC{rows[n][1]}_IN{rows[n][2]}")
                    break
            else:
                if fixed is not None:
                    raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(fixed)}, which is not usable for adc: "
                                     + (usable(fixed, d["name"], True) or "no ADC input there"))
                raise SystemExit(f"pins: no free ADC pin for '{d['name']}' on {board.name}")
        elif role == "pwm":
            hz = int(d.get("hz", 1000))
            pins = [fixed] if fixed is not None else sorted(board.header, key=lambda n: (n in board.extra or n in board.shared, _abilities(board, n), board.header.index(n)))
            chosen = None
            for n in pins:
                if usable(n, d["name"], fixed is not None):
                    continue
                for t in PWM_ORDER:   # the timer Pwm::begin() takes for this pin
                    if t in counting:
                        continue   # Pwm::begin() moves on to another timer
                    rows_t = [r for r in board.af["kTimCh"] if r[1] == t and r[3] == n]
                    ch = [r[2] for r in rows_t]
                    if ch and timers.get(t, hz) == hz and (t, ch[0]) not in channels and fits(rows_t[0]):
                        chosen = (n, t, ch[0], rows_t[0])
                        break
                    if ch and timers.get(t, hz) == hz:
                        break   # Pwm::begin() would take this timer and its channel is taken: not this pin
                if chosen:
                    break
            if not chosen:
                if fixed is not None:
                    raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(fixed)}, which is not usable for pwm "
                                     f"at {hz} Hz: " + (usable(fixed, d["name"], True) or "no free timer channel there"))
                raise SystemExit(f"pins: no free timer channel for '{d['name']}' (pwm {hz} Hz) on {board.name}")
            n, t, ch, row = chosen
            keep(row)
            timers[t] = hz
            channels.add((t, ch))
            take(i, d, n, f"TIM{t}_CH{ch}", detail=f"{hz} Hz, TIM{t} CH{ch}")
        else:   # output, input, input_irq, spi_cs
            if fixed is not None:
                why = usable(fixed, d["name"], True)
                if why:
                    raise SystemExit(f"pins: '{d['name']}' is locked to {pin_name(fixed)}, which is not usable for {role}: {why}")
                if role == "input_irq" and fixed % 16 in exti:
                    raise SystemExit(f"pins: '{d['name']}' on {pin_name(fixed)} needs EXTI line {fixed % 16}, "
                                     f"which '{exti[fixed % 16]}' already has")
                n = fixed
            else:
                pins = [n for n in board.header if not usable(n, d["name"], False)
                        and not (role == "input_irq" and n % 16 in exti)
                        and not (role in ("output", "spi_cs") and n in board.weak)]
                if not pins:
                    raise SystemExit(f"pins: no free pin for '{d['name']}' ({role}) on {board.name}")
                n = min(pins, key=lambda n: (n in board.extra or n in board.shared, _abilities(board, n), board.header.index(n)))
            if role == "input_irq":
                exti[n % 16] = d["name"]
            take(i, d, n, "OUTPUT" if role in ("output", "spi_cs") else "INPUT",
                 detail=f"EXTI line {n % 16}" if role == "input_irq" else "")
    return [out[i] for i in range(len(devices))]
