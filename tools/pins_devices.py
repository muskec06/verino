"""The pins of the devices in verino.yaml, from their drivers' manifests (docs/changes/0038 and 0039); loaded by tools/pins.py.

    devices:
      - {name: env, driver: bme280}                         # I2C bus MAIN
      - {name: flash, driver: w25q}                         # SPI bus MAIN and FLASH_CS
      - {name: radio, driver: sx1262, bus: spi:lora, optional: [reset]}

A device gets its bus (`bus: i2c`, `spi:lora`; the driver's own kind on bus MAIN when it is not said; a UART belongs to one device and
has its name) and the pins that its driver's constructor takes, named <device>_<pin>. A pin that `pins:` has under that name stays as it is
written there; what is left out in it (its role) comes from the driver. Optional pins come only when the device asks for them.
"""
from __future__ import annotations

import json
import os
import re
from pathlib import Path

PLATFORM = {"Stm32Board": "ststm32", "Nrf52Board": "nordicnrf52", "ImxrtBoard": "nxpimxrt", "NumicroBoard": "numicro", "Samd21Board": "atmelsam", "Board": "espressif32"}
BUS_PINS = {"i2c": (("sda", "i2c_sda"), ("scl", "i2c_scl")), "spi": (("sck", "spi_clk"), ("mosi", "spi_mosi"), ("miso", "spi_miso")),
            "uart": (("tx", "uart_tx"), ("rx", "uart_rx"))}
MODE = {"output": "Output", "input": "Input", "input_irq": "Input", "input_pull": "InputPullup"}


def ident(name) -> str:
    return re.sub(r"\W", "_", str(name)).upper()


def manifest(driver: str, project: Path | None, drivers) -> dict | None:
    """library.json of a driver: the project's own copy first, then a clone that is there already (nothing is downloaded here)."""
    places = [project / "lib" / driver] if project else []
    repo = os.environ.get("VERINO_DRIVERS") or drivers.CACHE
    for d in [*places, Path(repo) / "drivers" / driver]:
        if (d / "library.json").is_file():
            return json.loads((d / "library.json").read_text())
    return None


def bus_of(device: dict, kind: str, written: list[dict]) -> tuple[str, str]:
    """(i2c | spi | uart | gpio, name of the bus)."""
    said, _, name = str(device.get("bus") or kind).lower().partition(":")
    if said not in BUS_PINS:
        return said, ""
    if not name and said == "uart":
        on_main = any(str(p.get("role", "")).startswith("uart_") and ident(p.get("bus", "MAIN")) == "MAIN" for p in written)
        name = "main" if on_main else str(device["name"])
    return said, ident(name or "main")


def expand(brief: dict, board, project: Path | None, drivers) -> tuple[list[dict], list[dict], list[str]]:
    """(pins to solve, what the devices are for set_up(), notes for the user)."""
    written = [dict(p) for p in brief.get("pins") or []]
    devices = brief.get("devices") or []
    named = {ident(p.get("name")): p for p in written}
    out, told, notes, platform = list(written), [], [], PLATFORM[type(board).__name__]
    names = [ident(d.get("name")) for d in devices]
    if twice := sorted({n for n in names if names.count(n) > 1}):
        raise SystemExit(f"pins: two devices have the name {twice[0].lower()}")

    def add(pin: dict):
        have = named.get(ident(pin["name"]))
        if have is None:
            named[ident(pin["name"])] = pin
            out.append(pin)
        else:   # written by the user, in whole or in part
            for k, v in pin.items():
                have.setdefault(k, v)
    for d in devices:
        name, driver = str(d["name"]), d.get("driver")
        m = manifest(str(driver), project, drivers) if driver else None
        if m is None:
            notes.append(f"{name}: the driver {driver} is in neither lib/ nor a clone of verino-drivers, so only the pins written in verino.yaml are solved "
                         "(`pio run -t drivers` copies it, then `pio run -t pins`)")
            continue
        v = m.get("verino", {})
        runs = m.get("platforms", "*")
        if runs != "*" and platform not in runs:
            raise SystemExit(f"pins: the driver {driver} ('{name}') does not run on {board.name} ({platform}); it runs on {', '.join(p for p in runs if p != 'native')}")
        kind, bus = bus_of(d, v.get("bus", "gpio"), written)
        if v.get("bus") in BUS_PINS and kind != v["bus"]:
            raise SystemExit(f"pins: '{name}' has bus {d.get('bus')}, but the driver {driver} talks {v['bus']}")
        if kind in BUS_PINS:
            for part, role in BUS_PINS[kind]:
                if any(p.get("role") == role and ident(p.get("bus", "MAIN")) == bus for p in out):
                    continue
                pin = {"name": f"i2c_{part}" if (kind, bus) == ("i2c", "MAIN") else part if bus == "MAIN" else f"{bus.lower()}_{part}", "role": role}
                add(pin if bus == "MAIN" else {**pin, "bus": bus.lower()})
        pins, asked = v.get("pins", {}), d.get("optional") or []
        may = [p for p, x in pins.items() if drivers.pin_of(x)["optional"]]
        asked = may if asked is True else [asked] if isinstance(asked, str) else list(asked)
        if wrong := [p for p in asked if p not in may]:
            raise SystemExit(f"pins: '{name}' asks for the optional pin {wrong[0]}; the driver {driver} has {', '.join(may) or 'none'}")
        got, left = [], []
        for p, x in pins.items():
            full = f"{name}_{p}"
            if p in may and p not in asked and ident(full) not in named:
                left.append(p)
                continue
            add({"name": full, "role": drivers.pin_of(x)["role"]})
            got.append(ident(full))
        told.append({"name": name, "driver": driver, "bus": f"{kind.upper()}_{bus}" if bus else "", "pins": got, "left": left})
    return out, told, notes


def set_up(res, told: list[dict], hz: dict, bus_roles: dict) -> list[str]:
    """Comment lines for the end of pins.h: the objects of the app, to be copied without the slashes."""
    taken = {p for t in told for p in t["pins"]}
    lines, encoders, seen = [], {}, []
    for a in res:
        const, var = f"pins::{ident(a.name)}", ident(a.name).lower()
        if a.role in bus_roles:
            kind = bus_roles[a.role][0]
            if (kind, a.bus) not in seen:
                seen.append((kind, a.bus))
                obj = kind.lower() + ("" if ident(a.bus) == "MAIN" else f"_{ident(a.bus).lower()}")
                lines.append(f"vr::{kind.capitalize()} {obj}{{pins::{kind}_{a.bus}}};")
        elif ident(a.name) in taken:
            continue
        elif a.role in MODE:
            lines.append(f"vr::Pin {var}{{{const}, vr::{MODE[a.role]}}};")
        elif a.role == "pwm":
            lines.append(f"vr::Pwm {var}{{{const}, {hz.get(a.name, 1000)}}};")
        elif a.role in ("adc", "dac", "counter"):
            lines.append(f"vr::{ {'adc': 'AnalogIn', 'dac': 'AnalogOut', 'counter': 'Counter'}[a.role] } {var}{{{const}}};")
        elif a.role.startswith("encoder_"):
            pair = encoders.setdefault(ident(a.bus or hz.get((a.name, "bus"), "MAIN")), {})
            pair[a.role[-1]] = const
            if len(pair) == 2:
                bus = ident(a.bus or hz.get((a.name, "bus"), "MAIN"))
                lines.append(f"vr::Encoder encoder{'' if bus == 'MAIN' else '_' + bus.lower()}{{{pair['a']}, {pair['b']}}};")
        else:
            lines.append(f"// {const}: {a.role}")
    for t in told:
        what = ", ".join(([f"pins::{t['bus']}"] if t["bus"] else []) + [f"pins::{p}" for p in t["pins"]])
        lines.append(f"// {t['name']} ({t['driver']}): {what}" + (f"; optional and not wired: {', '.join(t['left'])}" if t["left"] else "") +
                     f"; its object is in lib/{t['driver']}/examples/basic")
    return ["// Set-up for the app, to copy without the slashes:", *(f"//   {x}" for x in lines), ""]
