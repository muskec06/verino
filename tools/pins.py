#!/usr/bin/env python3
"""Verino ESP32 pin solver.

    python tools/pins.py solve verino.yaml [--out include/pins.h] [--check-yaml build/pins.check.yaml] [--json]

Chip data comes from Espressif's esp-gpio-tool targets (chipdata/espressif, Apache-2.0).
Board/module facts the chip data cannot know come from chipdata/boards/<board>.yaml.
This tool only solves. Validation is done by Espressif's checker:

    espins-cli check build/pins.check.yaml

Design: v0.4, "ESP32 pin solver". Output is deterministic: same input, same bytes.
"""
from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
CHIPDATA = ROOT / "chipdata"

# Roles a device manifest can ask for. Digital roles go through the GPIO matrix.
OUTPUT_ROLES = {"output", "i2c_sda", "i2c_scl", "spi_clk", "spi_mosi", "spi_cs", "uart_tx"}
INPUT_ROLES = {"input", "input_irq", "spi_miso", "uart_rx"}
ROLES = OUTPUT_ROLES | INPUT_ROLES | {"adc"}
JTAG = {"MTCK", "MTDO", "MTMS", "MTDI"}


@dataclass
class Board:
    name: str
    chip: str
    soc: str | None
    gpio: dict[int, dict]
    blocked: dict[int, str]
    prefer: dict[str, int] = field(default_factory=dict)


@dataclass
class Assignment:
    name: str
    role: str
    gpio: int
    function: str
    notes: list[str] = field(default_factory=list)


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
    return Board(name, b["chip"], b.get("soc"), {int(k): v for k, v in chip["gpio"].items()}, blocked, b.get("prefer") or {})


def cost(g: dict, role: str) -> float:
    """Lower is better: free matrix pins first, special-function pins later, strapping last."""
    f = g.get("functions", [])
    c = 0.0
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


def candidates(board: Board, role: str, wifi: bool, used: set[int]) -> list[tuple[float, int, str]]:
    out = []
    for n, g in sorted(board.gpio.items()):
        if n in used or n in board.blocked:
            continue
        f = g.get("functions", [])
        if role in OUTPUT_ROLES and g.get("is_output") is False:
            continue  # input-only pin
        fn = {"output": "OUTPUT", "input": "INPUT", "input_irq": "INPUT"}.get(role, "")
        if role == "adc":
            adc = [x for x in f if x.startswith("ADC1")] or ([] if wifi else [x for x in f if x.startswith("ADC2")])
            if not adc:
                continue  # ADC2 is shared with Wi-Fi
            fn = adc[0]
        elif role.startswith("i2c_"):
            fn = "I2C0_" + role[4:].upper()
        out.append((cost(g, role), n, fn))
    return out


def solve(board: Board, devices: list[dict], wifi: bool) -> list[Assignment]:
    used: set[int] = set()
    result = []
    for d in devices:
        name, role = d["name"], d["role"]
        if role not in ROLES:
            raise SystemExit(f"pins: unknown role '{role}' for '{name}'. Known: {', '.join(sorted(ROLES))}")
        fixed = d.get("gpio")
        cands = candidates(board, role, wifi, used)
        if not cands:
            raise SystemExit(f"pins: no free pin for '{name}' ({role}) on {board.name}")
        byn = {n: (c, fn) for c, n, fn in cands}
        if fixed is not None:  # locked by the user
            if fixed not in byn:
                why = board.blocked.get(fixed, "used or not capable")
                raise SystemExit(f"pins: '{name}' is locked to GPIO{fixed}, which is not usable for {role}: {why}")
            n = fixed
        elif board.prefer.get(name, board.prefer.get(role)) in byn:
            n = board.prefer.get(name, board.prefer.get(role))
        else:
            n = min(cands)[1]
        used.add(n)
        a = Assignment(name, role, n, byn[n][1])
        if board.gpio[n].get("strapping"):
            a.notes.append(f"GPIO{n} is a strapping pin: {board.gpio[n]['strapping']}")
        result.append(a)
    return result


def render_pins_h(board: Board, res: list[Assignment]) -> str:
    lines = [f"// Generated by tools/pins.py for {board.name} -- do not edit", "#pragma once", "#include <verino.h>", "", "namespace pins {"]
    i2c = {a.role: a.gpio for a in res if a.role.startswith("i2c_")}
    for a in res:
        if a.role.startswith("i2c_"):
            continue
        lines.append(f"constexpr vr::PinId {a.name.upper()} = {a.gpio};".ljust(44) + f"// {a.role}")
    if i2c:
        sda, scl = i2c.get("i2c_sda"), i2c.get("i2c_scl")
        lines.append(f"constexpr vr::I2cBus I2C_MAIN{{0, {sda}, {scl}}};".ljust(44) + f"// I2C0: SDA=GPIO{sda}, SCL=GPIO{scl}")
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
