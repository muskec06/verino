#!/usr/bin/env python3
"""Board catalog: check chipdata/boards/*.yaml and export it for the workbench.

  python tools/boards.py check            # every board file is consistent
  python tools/boards.py json [board...]  # header, labels and on-board parts as JSON

Header entries, pin 1 first: an int is an ESP GPIO, "TX:21" is GPIO 21 printed as TX,
"PA0" is an STM32, NuMicro or SAM D21 pin, "P0.13" an nRF52 one, "GPIO1_IO09" an i.MX RT pad, "D13:PA5" is PA5 printed as D13, anything else (GND, 3V3, 5V, EN, RST, NRST, VBAT) is a power or control pin.
`shared` lists the pins that two header positions carry on purpose (A4 and D14 on some Arduino headers).
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
CHIPDATA = ROOT / "chipdata"
POWER = {"GND", "3V3", "5V", "EN", "RST", "NRST", "VBAT", "VIN", "IOREF", "AREF", "NC",
         "E5V", "U5V", "VDD", "AVDD", "AGND", "BOOT0"}   # the last ones: ST morpho connectors
PARTS = {"led", "button", "ws2812"}
STM_PIN = re.compile(r"^(P([A-K]\d{1,2}|0\.[0-3]\d|1\.[01]\d)|GPIO[1-5]_IO[0-3]\d)$")   # and nRF52, i.MX RT


def parse_pin(entry, esp: bool) -> dict:
    """One header entry -> {label, gpio|pin|power}."""
    if isinstance(entry, int):
        return {"label": f"IO{entry}", "gpio": entry}
    s = str(entry)
    if esp and ":" in s:
        label, n = s.split(":", 1)
        return {"label": label, "gpio": int(n)}
    if not esp and STM_PIN.match(s):
        return {"label": s, "pin": s}
    if not esp and ":" in s and STM_PIN.match(s.split(":", 1)[1]):   # "D13:PA5": printed label, STM32 pin
        label, pin = s.split(":", 1)
        return {"label": label, "pin": pin}
    if s in POWER:
        return {"label": s, "power": s}
    raise ValueError(f"unknown header entry {entry!r}")


def load(path: Path) -> dict:
    b = yaml.safe_load(path.read_text())
    esp = (CHIPDATA / "espressif" / f"{b['chip']}.yaml").exists()
    out = {"board": b["board"], "chip": b["chip"], "family": "esp32" if esp else "nrf52" if b["chip"].startswith("nrf52")
           else "imxrt" if b["chip"].startswith("mimxrt") else "numicro" if b["chip"].startswith(("m031", "m032"))
           else "samd21" if b["chip"].startswith("samd21") else "stm32",
           "header": {row: [parse_pin(e, esp) for e in pins] for row, pins in (b.get("header") or {}).items()},
           "morpho": {row: [parse_pin(e, esp) if e is not None else {"label": "", "power": "?"} for e in pins]
                      for row, pins in (b.get("morpho") or {}).items()},
           "labels": dict(b.get("labels") or {}), "onboard": list(b.get("onboard") or []),
           "taken": {str(k): v for k, v in (b.get("taken") or {}).items()}, "shared": list(b.get("shared") or [])}
    return out


def check_board(path: Path) -> list[str]:
    errs: list[str] = []
    text = path.read_text()
    if "Source" not in text.split("\n", 3)[0] + text.split("\n", 3)[1] + text.split("\n", 3)[2]:
        errs.append("no '# Source' comment in the first lines")
    try:
        b = load(path)
    except (ValueError, KeyError) as e:
        return errs + [str(e)]
    if b["board"] != path.stem:
        errs.append(f"board '{b['board']}' does not match the file name")
    gpios: set = set()
    if b["family"] == "esp32":
        chip = yaml.safe_load((CHIPDATA / "espressif" / f"{b['chip']}.yaml").read_text())
        valid = {int(k) for k in chip["gpio"]}
        for row in b["header"].values():
            for e in row:
                if "gpio" in e:
                    if e["gpio"] not in valid:
                        errs.append(f"header GPIO{e['gpio']} does not exist on {b['chip']}")
                    if e["gpio"] in gpios:
                        errs.append(f"GPIO{e['gpio']} appears twice in the header")
                    gpios.add(e["gpio"])
        for label, n in b["labels"].items():
            if n not in valid:
                errs.append(f"label {label}: GPIO{n} does not exist on {b['chip']}")
            gpios.add(n)
    else:
        for row in b["header"].values():
            for e in row:
                if "pin" in e:
                    if e["pin"] in gpios and e["pin"] not in b["shared"]:
                        errs.append(f"{e['pin']} appears twice in the header")
                    gpios.add(e["pin"])
        morpho: set = set()   # the morpho connectors repeat the Arduino pins; each pin once per connector set
        for row in b["morpho"].values():
            for e in row:
                if "pin" in e:
                    if e["pin"] in morpho:
                        errs.append(f"{e['pin']} appears twice on the morpho connectors")
                    morpho.add(e["pin"])
        if morpho and not gpios <= morpho:
            errs.append("header pins missing on the morpho connectors: " + ", ".join(sorted(gpios - morpho)))
        gpios |= morpho
    for d in b["onboard"]:
        if d.get("part") not in PARTS:
            errs.append(f"on-board part {d.get('part')!r} is not one of {sorted(PARTS)}")
        if d.get("part") in ("led", "button") and d.get("active") not in ("low", "high"):
            errs.append(f"on-board {d.get('name')}: 'active' must be low or high")
        if gpios and d.get("pin") not in gpios and str(d.get("pin")) not in b["taken"]:
            errs.append(f"on-board {d.get('name')} pin {d.get('pin')} is neither on the header nor taken")
    return errs


def load_all() -> list[dict]:
    return [load(f) for f in sorted((CHIPDATA / "boards").glob("*.yaml"))]


def main(argv: list[str]) -> int:
    cmd = argv[0] if argv else "check"
    files = sorted((CHIPDATA / "boards").glob("*.yaml"))
    if cmd == "check":
        bad = 0
        for f in files:
            for e in check_board(f):
                print(f"{f.relative_to(ROOT)}: {e}")
                bad += 1
        print(f"boards: {len(files)} files, {bad} problems")
        return 1 if bad else 0
    if cmd == "json":
        want = set(argv[1:])
        print(json.dumps([load(f) for f in files if not want or f.stem in want], indent=1))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
