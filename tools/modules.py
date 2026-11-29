#!/usr/bin/env python3
"""Module catalog: check chipdata/modules/*.yaml and export it for the workbench.

  python tools/modules.py check
  python tools/modules.py json

A module is a breakout board a user buys: the chip on it (a Simora model / Verino driver name),
its bus, default address and the jumpers that change it, the printed pin labels and the supply.
Generic no-name breakouts are not listed: the workbench offers "<chip> breakout" from the chip alone.
Simora checks that `chip` is a model and that every address is one the chip allows.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
MODULES = ROOT / "chipdata" / "modules"
BUSES = {"i2c", "spi", "uart", "gpio"}
SIGNALS = {"scl", "sda", "sck", "mosi", "miso", "cs", "tx", "rx", "data"}
REQUIRED = ("module", "name", "vendor", "chip", "bus", "pins")


def load(path: Path) -> dict:
    return yaml.safe_load(path.read_text())


def load_all() -> list[dict]:
    return [load(f) for f in sorted(MODULES.glob("*.yaml"))]


def check_module(path: Path) -> list[str]:
    text = path.read_text()
    errs = [] if text.startswith("# Source:") else ["first line must be '# Source: ...'"]
    m = load(path)
    errs += [f"missing '{k}'" for k in REQUIRED if k not in m]
    if errs and any(e.startswith("missing") for e in errs):
        return errs
    if m["module"] != path.stem:
        errs.append(f"module '{m['module']}' does not match the file name")
    if m["bus"] not in BUSES:
        errs.append(f"bus '{m['bus']}' is not one of {sorted(BUSES)}")
    if m["bus"] == "i2c":
        if not isinstance(m.get("address"), int):
            errs.append("an I2C module needs a default 'address'")
        opts = m.get("address_options") or {}
        for a, how in opts.items():
            if not isinstance(a, int) or not isinstance(how, str) or not how:
                errs.append(f"address option {a!r} needs a text saying how to select it (quote it)")
        if m.get("address") in opts:
            errs.append("the default address is also listed as an option")
    if len(set(m["pins"])) != len(m["pins"]):
        errs.append("a pin label appears twice")
    for label, sig in (m.get("signals") or {}).items():
        if label not in m["pins"]:
            errs.append(f"signal pin '{label}' is not in pins")
        if sig not in SIGNALS:
            errs.append(f"signal '{sig}' is not one of {sorted(SIGNALS)}")
    s = m.get("supply")
    if s is not None and not (isinstance(s, list) and len(s) == 2 and 0 < s[0] <= s[1] <= 24):
        errs.append("supply must be [min_v, max_v]")
    return errs


def main(argv: list[str]) -> int:
    cmd = argv[0] if argv else "check"
    files = sorted(MODULES.glob("*.yaml"))
    if cmd == "check":
        bad = 0
        for f in files:
            for e in check_module(f):
                print(f"{f.relative_to(ROOT)}: {e}")
                bad += 1
        print(f"modules: {len(files)} files, {bad} problems")
        return 1 if bad else 0
    if cmd == "json":
        print(json.dumps(load_all(), indent=1))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
