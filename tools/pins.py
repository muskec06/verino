#!/usr/bin/env python3
"""Verino ESP32 pin solver.

    python tools/pins.py solve verino.yaml [--out include/pins.h] [--check-yaml build/pins.check.yaml] [--json]

Chip data comes from Espressif's esp-gpio-tool targets (chipdata/espressif, Apache-2.0).
Board/module facts the chip data cannot know come from chipdata/boards/<board>.yaml.
This tool only solves. Validation is done by Espressif's checker:

    espins-cli check build/pins.check.yaml

The check file uses the checker's own signal names (I2C0_SDA, VSPICLK / SPI3CLK, U2TXD, ADC1_CH6,
OUTPUT, INPUT), expanded from the peripheral templates in the chip data.

Brief entries: {name, role, gpio?, bus?}. Bus pins (i2c_*, spi_clk/mosi/miso, uart_tx/rx) are
grouped by `bus` (default MAIN) into one descriptor each in pins.h: vr::I2cBus I2C_MAIN,
vr::SpiBus SPI_MAIN, vr::UartBus UART_GPS. spi_cs is a plain output (Verino drives CS as GPIO).

Design: v0.4, "ESP32 pin solver". Output is deterministic: same input, same bytes.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
CHIPDATA = ROOT / "chipdata"

# Roles a device manifest can ask for. Digital roles go through the GPIO matrix.
BUS_ROLES = {
    "i2c_sda": ("I2C", "SDA"), "i2c_scl": ("I2C", "SCL"),
    "spi_clk": ("SPI", "CLK"), "spi_mosi": ("SPI", "D"), "spi_miso": ("SPI", "Q"),
    "uart_tx": ("UART", "TXD"), "uart_rx": ("UART", "RXD"),
}
OUTPUT_ROLES = {"output", "spi_cs", "i2c_sda", "i2c_scl", "spi_clk", "spi_mosi", "uart_tx"}
INPUT_ROLES = {"input", "input_irq", "spi_miso", "uart_rx"}
ROLES = OUTPUT_ROLES | INPUT_ROLES | {"adc"}
JTAG = {"MTCK", "MTDO", "MTMS", "MTDI"}
# Bus ports Verino uses when the board table does not say (ESP-IDF numbering: I2C_NUM_n,
# SPIn_HOST, UART_NUM_n). SPI1 is the flash; UART0 is the console.
DEFAULT_PORTS = {"I2C": [0, 1], "SPI": [2, 3], "UART": [1, 2]}
DESCRIPTOR = {"I2C": ("I2cBus", ("SDA", "SCL")), "SPI": ("SpiBus", ("CLK", "D", "Q")), "UART": ("UartBus", ("TXD", "RXD"))}


@dataclass
class Board:
    name: str
    chip: str
    soc: str | None
    gpio: dict[int, dict]
    blocked: dict[int, str]
    prefer: dict[str, int] = field(default_factory=dict)
    ports: dict[str, list[int]] = field(default_factory=dict)
    spi_names: list[str] = field(default_factory=list)  # SPI instance names: SPI, HSPI, VSPI / SPI, FSPI, SPI3


@dataclass
class Assignment:
    name: str
    role: str
    gpio: int
    function: str
    notes: list[str] = field(default_factory=list)
    bus: str = ""
    port: int | None = None


def load_board(name: str) -> Board:
    bfile = CHIPDATA / "boards" / f"{name}.yaml"
    if not bfile.exists():
        raise SystemExit(f"pins: unknown board '{name}' (no {bfile.relative_to(ROOT)})")
    b = yaml.safe_load(bfile.read_text())
    chip = yaml.safe_load((CHIPDATA / "espressif" / f"{b['chip']}.yaml").read_text())
    soc = chip.get("soc", {}).get(b.get("soc"), {})
    blocked: dict[int, str] = {}
    for n in soc.get("reserved_pins", []):
        blocked[n] = "flash/PSRAM (chip data)"
    for n in soc.get("not_connected", []):
        blocked[n] = "not connected (chip data)"
    for n, why in (b.get("module_reserved") or {}).items():
        blocked[int(n)] = f"{why} (module)"
    for n, why in (b.get("taken") or {}).items():
        blocked[int(n)] = str(why)
    ports = {k: list(b.get("ports", {}).get(k.lower(), v)) for k, v in DEFAULT_PORTS.items()}
    spi_names = chip.get("peripheral", {}).get("SPI", {}).get("subname", ["SPI", "SPI2", "SPI3"])
    return Board(name, b["chip"], b.get("soc"), {int(k): v for k, v in chip["gpio"].items()}, blocked,
                 b.get("prefer") or {}, ports, list(spi_names))


def signal(board: Board, kind: str, port: int, part: str) -> str:
    """The checker's name for one bus signal: I2C0_SDA, VSPICLK, FSPID, SPI3Q, U2TXD."""
    if kind == "I2C":
        return f"I2C{port}_{part}"
    if kind == "SPI":
        return f"{board.spi_names[port - 1]}{part}"
    return f"U{port}{part}"


def cost(g: dict, role: str, want: str = "") -> float:
    """Lower is better: free matrix pins first, special-function pins later, strapping last.
    A pin whose IO_MUX function is the wanted bus signal is best (full speed, no matrix)."""
    f = g.get("functions", [])
    c = 0.0
    if want and want in f:
        c -= 20
    if g.get("strapping"):
        c += 100
    if JTAG & set(f):
        c += 40
    if any(x.startswith("ADC") for x in f) and role != "adc":
        c += 10  # keep ADC pins for analog
    if any(x.startswith("TOUCH") for x in f):
        c += 3
    if any(x.startswith("XTAL_32K") for x in f):
        c += 5
    if role in ("input", "input_irq") and g.get("rtc"):
        c -= 1  # RTC pins can wake the chip from deep sleep
    return c


def candidates(board: Board, role: str, wifi: bool, used: set[int], want: str = "") -> list[tuple[float, int, str]]:
    out = []
    for n, g in sorted(board.gpio.items()):
        if n in used or n in board.blocked:
            continue
        f = g.get("functions", [])
        if role in OUTPUT_ROLES and g.get("is_output") is False:
            continue  # input-only pin
        fn = {"output": "OUTPUT", "spi_cs": "OUTPUT", "input": "INPUT", "input_irq": "INPUT"}.get(role, want)
        if role == "adc":
            adc = [x for x in f if x.startswith("ADC1")] or ([] if wifi else [x for x in f if x.startswith("ADC2")])
            if not adc:
                continue  # ADC2 is shared with Wi-Fi
            fn = adc[0]
        c = cost(g, role, want)
        if n in board.prefer.values() and board.prefer.get(role) != n:
            c += 2  # keep the board's default pins (I2C, LED...) for what they are wired to
        out.append((c, n, fn))
    return out


def priority(board: Board, d: dict) -> int:
    """Scarce choices first: locked pins, bus pins (IO_MUX), board defaults, ADC, the rest."""
    if d.get("gpio") is not None:
        return 0
    if d["role"] in BUS_ROLES:
        return 1
    if d["name"] in board.prefer or d["role"] in board.prefer:
        return 2
    return 3 if d["role"] == "adc" else 4


def solve(board: Board, devices: list[dict], wifi: bool) -> list[Assignment]:
    used: set[int] = set()
    ports: dict[tuple[str, str], int] = {}   # (kind, bus) -> port, in order of first appearance
    free_ports = {k: list(v) for k, v in board.ports.items()}
    for d in devices:
        if d.get("role") in BUS_ROLES:
            key = (BUS_ROLES[d["role"]][0], str(d.get("bus", "MAIN")).upper())
            if key not in ports:
                if not free_ports[key[0]]:
                    raise SystemExit(f"pins: no free {key[0]} port for bus '{key[1]}' on {board.name}")
                ports[key] = free_ports[key[0]].pop(0)
    done: dict[int, Assignment] = {}
    order = sorted(range(len(devices)), key=lambda i: (priority(board, devices[i]), i))
    for i in order:
        d = devices[i]
        name, role = d["name"], d["role"]
        if role not in ROLES:
            raise SystemExit(f"pins: unknown role '{role}' for '{name}'. Known: {', '.join(sorted(ROLES))}")
        want, bus, port = "", "", None
        if role in BUS_ROLES:
            kind, part = BUS_ROLES[role]
            bus = str(d.get("bus", "MAIN")).upper()
            port = ports[(kind, bus)]
            want = signal(board, kind, port, part)
        fixed = d.get("gpio")
        cands = candidates(board, role, wifi, used, want)
        if not cands:
            raise SystemExit(f"pins: no free pin for '{name}' ({role}) on {board.name}")
        byn = {n: (c, fn) for c, n, fn in cands}
        pref = board.prefer.get(name, board.prefer.get(role))
        if fixed is not None:  # locked by the user
            if fixed not in byn:
                why = board.blocked.get(fixed, "used or not capable")
                raise SystemExit(f"pins: '{name}' is locked to GPIO{fixed}, which is not usable for {role}: {why}")
            n = fixed
        elif pref in byn:
            n = pref
        else:
            n = min(cands)[1]
        used.add(n)
        a = Assignment(name, role, n, byn[n][1], bus=bus, port=port)
        g = board.gpio[n]
        if g.get("strapping"):
            a.notes.append(f"GPIO{n} is a strapping pin: {g['strapping']}")
        if want and want not in g.get("functions", []) and role in BUS_ROLES and BUS_ROLES[role][0] != "I2C":
            a.notes.append(f"{want} on GPIO{n} goes through the GPIO matrix (lower maximum clock than IO_MUX pins)")
        if a.function.startswith("ADC2"):
            a.notes.append("ADC2 cannot be read while Wi-Fi is running")
        done[i] = a
    result = [done[i] for i in range(len(devices))]   # brief order, independent of solving order
    check_buses(result)
    return result


def check_buses(res: list[Assignment]) -> None:
    """The checker's required-signal rules, applied before a check file is written:
    I2C needs SDA and SCL; single SPI needs CLK and D or Q; a UART needs TX or RX."""
    for kind, bus, _, parts in buses(res):
        missing = ""
        if kind == "I2C" and not {"SDA", "SCL"} <= set(parts):
            missing = "both i2c_sda and i2c_scl"
        elif kind == "SPI" and ("CLK" not in parts or not {"D", "Q"} & set(parts)):
            missing = "spi_clk and at least one of spi_mosi / spi_miso"
        if missing:
            raise SystemExit(f"pins: {kind} bus '{bus}' needs {missing}")


def buses(res: list[Assignment]) -> list[tuple[str, str, int, dict[str, int]]]:
    """(kind, bus, port, part -> gpio) in order of first appearance."""
    out: dict[tuple[str, str], tuple[int, dict[str, int]]] = {}
    for a in res:
        if a.role in BUS_ROLES:
            kind, part = BUS_ROLES[a.role]
            out.setdefault((kind, a.bus), (a.port, {}))[1][part] = a.gpio
    return [(k, b, p, parts) for (k, b), (p, parts) in out.items()]


def ident(name: str) -> str:
    return re.sub(r"\W", "_", name).upper()


def render_pins_h(board: Board, res: list[Assignment]) -> str:
    lines = [f"// Generated by tools/pins.py for {board.name} -- do not edit", "#pragma once", "#include <verino.h>", "", "namespace pins {"]
    for a in res:
        if a.role not in BUS_ROLES:
            lines.append(f"{f'constexpr vr::PinId {ident(a.name)} = {a.gpio};':<43} // {a.role}")
    for kind, bus, port, parts in buses(res):
        typ, order = DESCRIPTOR[kind]
        args = [str(port)] + [str(parts[p]) if p in parts else "vr::kNoPin" for p in order]
        desc = ", ".join(f"{signal(board, kind, port, p)}=GPIO{parts[p]}" for p in order if p in parts)
        code = f"constexpr vr::{typ} {kind}_{bus}{{{', '.join(args)}}};"
        lines.append(f"{code:<43} // {desc}")
    lines += ["}  // namespace pins", ""]
    return "\n".join(lines)


def render_check_yaml(board: Board, res: list[Assignment]) -> str:
    lines = [f"# Generated by tools/pins.py -- run: espins-cli check <this file>", f"chip: {board.chip}"]
    if board.soc:
        lines.append(f"soc: {board.soc}")
    lines.append("")
    lines += [f"{a.gpio}: {a.function}".ljust(20) + f"# {a.name}" for a in res]
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="pins.py")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("solve", help="assign pins for the devices in verino.yaml")
    s.add_argument("brief", type=Path)
    s.add_argument("--out", type=Path, help="write pins.h here")
    s.add_argument("--check-yaml", type=Path, help="write the esp-gpio-tool check file here")
    s.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)

    brief = yaml.safe_load(args.brief.read_text())
    board = load_board(brief["board"])
    res = solve(board, brief.get("pins", []), wifi=bool(brief.get("wifi", False)))
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(render_pins_h(board, res))
    if args.check_yaml:
        args.check_yaml.parent.mkdir(parents=True, exist_ok=True)
        args.check_yaml.write_text(render_check_yaml(board, res))
    if args.json:
        print(json.dumps({"board": board.name, "chip": board.chip, "pins": [a.__dict__ for a in res]}, indent=2))
    else:
        for a in res:
            print(f"{a.name:12} {a.role:10} GPIO{a.gpio:<3} {a.function}" + ("".join(f"\n  note: {x}" for x in a.notes)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
