#!/usr/bin/env python3
"""Size benchmark: the same weather-station app (and an LED blink) as Verino, Arduino and
CubeMX + HAL / plain ESP-IDF, built with PlatformIO; flash and RAM in one table.

    python bench/size/run.py                         build all, print the table
    python bench/size/run.py --json out.json --markdown out.md
    python bench/size/run.py --compare bench/size/results.json [--max-growth 5]
    python bench/size/run.py --only blackpill_f411ce --write-baseline

The Verino app is examples/weather itself, so the table always measures the current code.
Sizes are PlatformIO's "Flash"/"RAM" lines (text + data, data + bss). --compare prints the change
against a stored result and, with --max-growth, fails when a Verino entry's flash or RAM grew by more than that
many percent. --write-baseline stores the result in bench/size/results.json.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
BASELINE = HERE / "results.json"

# (program, flavour, board, project, env)
MATRIX = [
    ("weather", "Verino", "blackpill_f411ce", "examples/weather", "blackpill_f411ce"),
    ("weather", "Arduino", "blackpill_f411ce", "bench/size/arduino", "blackpill_app"),
    ("weather", "CubeMX + HAL", "blackpill_f411ce", "bench/size/cube", "blackpill_app"),
    ("weather", "Verino", "esp32dev", "examples/weather", "esp32dev"),
    ("weather", "Arduino", "esp32dev", "bench/size/arduino", "esp32dev_app"),
    ("blink", "Verino", "blackpill_f411ce", "bench/size/verino_blink", "blackpill_blink"),
    ("blink", "Arduino", "blackpill_f411ce", "bench/size/arduino", "blackpill_blink"),
    ("blink", "CubeMX + HAL", "blackpill_f411ce", "bench/size/cube", "blackpill_blink"),
    ("blink", "Verino", "esp32dev", "bench/size/verino_blink", "esp32dev_blink"),
    ("blink", "Arduino", "esp32dev", "bench/size/arduino", "esp32dev_blink"),
    ("blink", "ESP-IDF", "esp32dev", "bench/size/espidf_blink", "esp32dev_blink"),
    ("sketch oled", "Verino", "blackpill_f411ce", "examples/arduino_oled", "blackpill_f411ce"),
    ("sketch oled", "Arduino", "blackpill_f411ce", "bench/size/arduino", "blackpill_sketch_oled"),
    ("sketch oled", "Verino", "esp32dev", "examples/arduino_oled", "esp32dev"),
    ("sketch oled", "Arduino", "esp32dev", "bench/size/arduino", "esp32dev_sketch_oled"),
    ("sketch spi", "Verino", "blackpill_f411ce", "examples/arduino_spi", "blackpill_f411ce"),
    ("sketch spi", "Arduino", "blackpill_f411ce", "bench/size/arduino", "blackpill_sketch_spi"),
    ("sketch spi", "Verino", "esp32dev", "examples/arduino_spi", "esp32dev"),
    ("sketch spi", "Arduino", "esp32dev", "bench/size/arduino", "esp32dev_sketch_spi"),
    ("sketch rtc", "Verino", "blackpill_f411ce", "examples/arduino_rtc", "blackpill_f411ce"),
    ("sketch rtc", "Arduino", "blackpill_f411ce", "bench/size/arduino", "blackpill_sketch_rtc"),
    ("sketch rtc", "Verino", "esp32dev", "examples/arduino_rtc", "esp32dev"),
    ("sketch rtc", "Arduino", "esp32dev", "bench/size/arduino", "esp32dev_sketch_rtc"),
]
FLAVOURS = ["Verino", "Arduino", "CubeMX + HAL", "ESP-IDF"]
SIZE = re.compile(r"^(Flash|RAM):.*?\(used (\d+) bytes", re.M)


def parse_sizes(log: str) -> dict:
    found = {k.lower(): int(v) for k, v in SIZE.findall(log)}
    if "flash" not in found or "ram" not in found:
        raise ValueError("no Flash/RAM lines in the build output")
    return found


def build(project: str, env: str, log_dir: Path) -> dict:
    # ESP-IDF reuses an existing sdkconfig.<env> and only adds new options to it, so a file left by an
    # older IDF would carry its settings into the measurement. Start from sdkconfig.defaults every time.
    stale = ROOT / project / f"sdkconfig.{env}"
    if stale.is_file():
        stale.unlink()
    r = subprocess.run(["pio", "run", "-d", str(ROOT / project), "-e", env], capture_output=True, text=True)
    log = r.stdout + r.stderr
    (log_dir / f"{project.replace('/', '_')}-{env}.log").write_text(log)
    if r.returncode:
        raise RuntimeError(f"{project} -e {env} failed:\n" + "\n".join(log.splitlines()[-30:]))
    return parse_sizes(log)


def git_describe() -> str:
    r = subprocess.run(["git", "-C", str(ROOT), "describe", "--tags", "--always", "--dirty"], capture_output=True, text=True)
    return r.stdout.strip() or "unknown"


def table(result: dict) -> str:
    """Markdown: one row per program and board, one column per flavour ("flash / RAM" bytes)."""
    rows: dict[tuple, dict] = {}
    for e in result["entries"]:
        rows.setdefault((e["program"], e["board"]), {})[e["flavour"]] = e
    cols = [f for f in FLAVOURS if any(f in r for r in rows.values())]
    out = [f"Flash / RAM in bytes. Verino {result['verino']}, {result['date']}.", "",
           "| Program | Board | " + " | ".join(cols) + " | Verino vs Arduino (flash) |",
           "| --- | --- |" + " --- |" * (len(cols) + 1)]
    for (prog, board), r in rows.items():
        cells = [f"{r[c]['flash']:,} / {r[c]['ram']:,}".replace(",", " ") if c in r else "—" for c in cols]
        ratio = f"{100 * r['Verino']['flash'] / r['Arduino']['flash']:.0f} %" if "Verino" in r and "Arduino" in r else "—"
        out.append(f"| {prog} | {board} | " + " | ".join(cells) + f" | {ratio} |")
    return "\n".join(out) + "\n"


def compare(result: dict, base: dict, max_growth: float | None) -> tuple[str, bool]:
    key = lambda e: (e["program"], e["flavour"], e["board"])  # noqa: E731
    old = {key(e): e for e in base.get("entries", [])}
    lines, ok = [f"Change against {base.get('verino', '?')} ({base.get('date', '?')}):", ""], True
    for e in result["entries"]:
        o = old.get(key(e))
        if not o:
            continue
        d = e["flash"] - o["flash"]
        pct = 100 * d / o["flash"]
        dr = e["ram"] - o["ram"]
        rpct = 100 * dr / o["ram"] if o["ram"] else 0.0
        flag = ""
        if e["flavour"] == "Verino" and max_growth is not None:
            over = [n for n, p in (("flash", pct), ("RAM", rpct)) if p > max_growth]
            if over:
                flag, ok = f"  <- {' and '.join(over)} more than {max_growth:g} %", False
        lines.append(f"- {e['program']} / {e['flavour']} / {e['board']}: flash {d:+d} B ({pct:+.1f} %), "
                     f"RAM {dr:+d} B ({rpct:+.1f} %){flag}")
    return "\n".join(lines) + "\n", ok


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--only", help="comma-separated boards, programs or flavours")
    ap.add_argument("--json"); ap.add_argument("--markdown")
    ap.add_argument("--compare"); ap.add_argument("--max-growth", type=float)
    ap.add_argument("--write-baseline", action="store_true",
                    help="store the result in results.json (with --only: replace only the entries measured)")
    ap.add_argument("--logs", default=str(ROOT / ".pio" / "size-bench"))
    a = ap.parse_args(argv)
    only = set(a.only.split(",")) if a.only else None
    log_dir = Path(a.logs)
    log_dir.mkdir(parents=True, exist_ok=True)
    entries = []
    for prog, flav, board, project, env in MATRIX:
        if only and not only & {prog, flav, board}:
            continue
        t0 = time.time()
        s = build(project, env, log_dir)
        entries.append({"program": prog, "flavour": flav, "board": board, "project": project, "env": env, **s})
        print(f"size: {prog:<8} {flav:<13} {board:<17} flash {s['flash']:>7} ram {s['ram']:>6}  ({time.time() - t0:.0f} s)",
              file=sys.stderr)
    result = {"verino": git_describe(), "date": time.strftime("%Y-%m-%d"), "entries": entries}
    md = table(result)
    ok = True
    if a.compare and Path(a.compare).is_file():
        text, ok = compare(result, json.loads(Path(a.compare).read_text()), a.max_growth)
        md += "\n" + text
    print(md)
    if a.json:
        Path(a.json).write_text(json.dumps(result, indent=1) + "\n")
    if a.markdown:
        Path(a.markdown).write_text(md)
    if a.write_baseline:
        stored = result
        if only and BASELINE.is_file():
            key = lambda e: (e["program"], e["flavour"], e["board"])  # noqa: E731
            new = {key(e): e for e in entries}
            old = json.loads(BASELINE.read_text())["entries"]
            stored = dict(result, entries=[new.pop(key(e), e) for e in old] + list(new.values()))
        BASELINE.write_text(json.dumps(stored, indent=1) + "\n")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
