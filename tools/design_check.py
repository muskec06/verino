#!/usr/bin/env python3
"""Check the repository against the design decisions in docs/design/decisions.yaml.

    python tools/design_check.py                 # table, exit 1 if an enforced decision fails
    python tools/design_check.py --json          # same, machine-readable
    python tools/design_check.py --since <rev>   # which decisions were added/changed/removed since a git revision

It also holds the examples to one app for every chip (`one_app`): what differs between boards is in boards/<board>/pins.h.

Used by Claude Code at the start of a session and after a design sync, and by CI.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
DECISIONS = ROOT / "docs" / "design" / "decisions.yaml"
PHASES = "ABCD"
# The network examples reach the network by Wi-Fi on one chip and by a W5500 on another: two different programs in one file.
TWO_WAYS = ("net_http", "net_mqtt", "net_server", "net_time", "web_dashboard")
CHIP_IF = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif)\b.*\b(ESP_PLATFORM|ARDUINO_ARCH_|CONFIG_IDF_|VR_BACKEND_|VR_BOARD_|STM32|NRF5|CPU_MIMXRT|M03)")
RAW_PIN = re.compile(r"\b\d+\s*\*\s*(16|32)\s*\+\s*\d+")   # port * 16 + pin


def current_phase() -> str:
    status = (ROOT / "docs" / "STATUS.md").read_text(encoding="utf-8")
    m = re.search(r"\*\*Phase:\*\*\s*([A-D])", status)
    return m.group(1) if m else "A"


def files(globs: list[str]) -> list[Path]:
    out: list[Path] = []
    for g in globs:
        out += [p for p in ROOT.glob(g) if p.is_file()]
    return sorted(set(out))


def run_check(check: dict) -> tuple[bool, str]:
    (kind, arg), = check.items()
    if kind == "file":
        ok = (ROOT / arg["path"]).exists()
        return ok, f"{arg['path']} {'exists' if ok else 'missing'}"
    pattern = re.compile(arg["pattern"])
    hits = []
    for p in files(arg["paths"]):
        for i, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if pattern.search(line):
                hits.append(f"{p.relative_to(ROOT)}:{i}")
    if kind == "grep":
        return bool(hits), (f"found in {hits[0]}" if hits else f"/{arg['pattern']}/ not found in {', '.join(arg['paths'])}")
    if kind == "absent":
        return not hits, ("not present" if not hits else f"forbidden /{arg['pattern']}/ at {', '.join(hits[:3])}")
    raise SystemExit(f"design_check: unknown check kind '{kind}'")


def evaluate(data: dict, phase: str) -> list[dict]:
    rows = []
    for d in data["decisions"]:
        enforced = PHASES.index(d["phase"]) <= PHASES.index(phase)
        checks = d.get("checks", [])
        results = [run_check(c) for c in checks]
        if not checks:
            state = "manual"
        elif all(ok for ok, _ in results):
            state = "ok"
        else:
            state = "fail" if enforced else "planned"
        rows.append({"id": d["id"], "phase": d["phase"], "state": state, "title": d["title"],
                     "details": [msg for ok, msg in results if not ok] or ([d["manual"]] if state == "manual" and d.get("manual") else [])})
    return rows


def one_app(root: Path = ROOT) -> dict:
    """The row for "one app for every chip": no chip #if and no port * 16 + pin in examples/*/src."""
    hits = []
    for p in sorted(root.glob("examples/*/src/**/*")):
        name = p.relative_to(root).parts[1]
        if p.suffix not in (".cpp", ".h") or name in TWO_WAYS:
            continue
        for i, line in enumerate(p.read_text(encoding="utf-8").splitlines(), 1):
            if CHIP_IF.search(line) or RAW_PIN.search(line):
                hits.append(f"{p.relative_to(root)}:{i}: {line.strip()[:80]}")
    return {"id": "APP-1", "phase": "C", "state": "fail" if hits else "ok",
            "title": "An example is one app for every chip; pins and buses are in boards/<board>/pins.h", "details": hits[:5]}


def diff_since(rev: str) -> dict:
    rel = DECISIONS.relative_to(ROOT).as_posix()
    old = subprocess.run(["git", "-C", str(ROOT), "show", f"{rev}:{rel}"], capture_output=True, text=True)
    old_d = {d["id"]: d for d in (yaml.safe_load(old.stdout)["decisions"] if old.returncode == 0 else [])}
    new_d = {d["id"]: d for d in yaml.safe_load(DECISIONS.read_text(encoding="utf-8"))["decisions"]}
    return {
        "added": sorted(set(new_d) - set(old_d)),
        "removed": sorted(set(old_d) - set(new_d)),
        "changed": sorted(i for i in set(new_d) & set(old_d) if new_d[i] != old_d[i]),
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="design_check.py")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--since", metavar="REV", help="git revision to diff decisions.yaml against")
    ap.add_argument("--allow-file", type=Path, help="known failures, one 'D-NNN <task>' per line (CI)")
    args = ap.parse_args(argv)

    data = yaml.safe_load(DECISIONS.read_text(encoding="utf-8"))
    version_file = (ROOT / "docs" / "DESIGN_VERSION").read_text().strip()
    problems = [] if version_file == data["design_version"] else [
        f"docs/DESIGN_VERSION is {version_file} but decisions.yaml is {data['design_version']}"]
    if args.since:
        d = diff_since(args.since)
        print(json.dumps(d, indent=2) if args.json else
              "\n".join(f"{k:8} {', '.join(v) or '-'}" for k, v in d.items()))
        return 0

    phase = current_phase()
    rows = [*evaluate(data, phase), one_app()]
    allowed = set()
    if args.allow_file and args.allow_file.exists():
        allowed = {ln.split()[0] for ln in args.allow_file.read_text().splitlines() if ln.strip() and not ln.startswith("#")}
    for r in rows:
        if r["state"] == "fail" and r["id"] in allowed:
            r["state"] = "known"
    failed = [r for r in rows if r["state"] == "fail"]
    if args.json:
        print(json.dumps({"design_version": data["design_version"], "phase": phase, "problems": problems,
                          "decisions": rows}, indent=2))
    else:
        print(f"design {data['design_version']}, phase {phase}")
        for p in problems:
            print(f"PROBLEM  {p}")
        for r in rows:
            print(f"{r['state']:8} {r['id']}  [{r['phase']}] {r['title'][:80]}")
            for msg in r["details"]:
                print(f"{'':10}- {msg}")
        counts = {s: sum(r["state"] == s for r in rows) for s in ("ok", "fail", "known", "planned", "manual")}
        print(" ".join(f"{k}={v}" for k, v in counts.items()))
    return 1 if failed or problems else 0


if __name__ == "__main__":
    sys.exit(main())
