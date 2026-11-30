#!/usr/bin/env python3
"""Hardware check: upload an example, read its serial log, check it against <project>/hwcheck.yaml,
write TEST_REPORT.md; then, on the maintainer's word, raise the drivers to the `hardware` level.

    python tools/hwcheck.py run examples/weather -e esp32dev [--port /dev/ttyUSB0] [--trace]
    python tools/hwcheck.py check examples/weather saved.log -e blackpill_f411ce     (no board)
    python tools/hwcheck.py promote hwcheck-out/esp32dev/report.json --drivers ../verino-drivers --confirm
    python tools/hwcheck.py sim examples/weather report.json [more.json] --driver bme280 --drivers ../verino-drivers

run: `pio run -t upload`, then the serial port (115200) for hwcheck.yaml `seconds`; prompts such as
"press the button" appear when the first reading arrived. --trace builds with -DVR_I2C_TRACE and saves
the I2C traffic as a replay script (i2c-<env>.txt) that a native test can load. The manual checks
(LED, display) are asked on the terminal; without a terminal they are recorded as not confirmed.

promote: needs a passing report with every manual check confirmed and --confirm (the maintainer's
statement that they watched the run). It sets `verino.level = "hardware"` and appends the board and
date to `verino.hardware` in each driver's library.json; run `tools/drivers.py index` afterwards.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


# ------------------------------------------------------------------ checking a log

def load_spec(project: Path) -> dict:
    import yaml
    f = project / "hwcheck.yaml"
    if not f.is_file():
        raise SystemExit(f"hwcheck: {f} not found")
    return yaml.safe_load(f.read_text())


def evaluate(spec: dict, log: str) -> list[dict]:
    """One result per expectation and per forbidden pattern: {name, ok, detail, evidence}."""
    lines = log.splitlines()
    out = []
    for e in spec.get("expect", []):
        rx = re.compile(e["line"])
        hits = [(ln, m) for ln in lines for m in [rx.search(ln)] if m]
        need = e.get("min_count", 1)
        bad = []
        for ln, m in hits:
            for k, (lo, hi) in (e.get("ranges") or {}).items():
                v = float(m.group(k))
                if not lo <= v <= hi:
                    bad.append(f"{k}={v} outside {lo}..{hi}: {ln.strip()}")
        ok = len(hits) >= need and not bad
        detail = f"{len(hits)} line(s), {need} needed" + (f"; {len(bad)} out of range" if bad else "")
        out.append({"name": e.get("name", e["line"]), "ok": ok, "detail": detail,
                    "evidence": bad[:3] or [h[0].strip() for h in hits[:2]]})
    for pat in spec.get("forbid", []):
        rx = re.compile(pat)
        hits = [ln.strip() for ln in lines if rx.search(ln)]
        out.append({"name": f"no line matching {pat}", "ok": not hits,
                    "detail": f"{len(hits)} line(s)" if hits else "none", "evidence": hits[:3]})
    return out


def i2c_script(log: str) -> str:
    """VR_I2C lines (VR_I2C_TRACE) joined back into a replay script."""
    out: list[str] = []
    for ln in log.splitlines():
        m = re.search(r"VR_I2C(\+?) (.*)$", ln.rstrip("\r"))
        if not m:
            continue
        if m.group(1) and out:
            out[-1] += " " + m.group(2).strip()
        else:
            out.append(m.group(2).strip())
    return "".join(f"{x}\n" for x in out)


# ------------------------------------------------------------------ the report

def git_commit() -> str:
    r = subprocess.run(["git", "-C", str(ROOT), "describe", "--tags", "--always", "--dirty"], capture_output=True, text=True)
    return r.stdout.strip() or "unknown"


def report_md(rep: dict) -> str:
    ok = rep["passed"]
    lines = [f"# Hardware check: {rep['example']} on {rep['env']}", "",
             f"- Result: **{'PASS' if ok else 'FAIL'}**",
             f"- Date: {rep['date']}; Verino {rep['verino']}; port {rep.get('port') or '-'}",
             f"- Log: {rep['log_lines']} lines in {rep['seconds']} s", "", "## Automatic checks", "",
             "| Check | Result | Detail |", "| --- | --- | --- |"]
    for c in rep["checks"]:
        lines.append(f"| {c['name']} | {'PASS' if c['ok'] else 'FAIL'} | {c['detail']} |")
    fails = [c for c in rep["checks"] if not c["ok"] and c["evidence"]]
    if fails:
        lines += ["", "Evidence:", ""] + [f"- {c['name']}: `{e}`" for c in fails for e in c["evidence"]]
    lines += ["", "## Seen by the person at the board", ""]
    for m in rep["manual"]:
        lines.append(f"- [{'x' if m['confirmed'] else ' '}] {m['text']}")
    if rep.get("trace"):
        lines += ["", f"I2C trace: `{rep['trace']}` ({rep['trace_lines']} transactions, replay-script format)."]
    lines += ["", "Drivers this run covers: " + ", ".join(rep["drivers"]) + ".",
              "They reach the `hardware` level only through `tools/hwcheck.py promote ... --confirm`."]
    return "\n".join(lines) + "\n"


def finish(spec: dict, log: str, example: str, env: str, out_dir: Path, port: str | None, manual: list[dict],
           seconds: float) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "serial.log").write_text(log)
    checks = evaluate(spec, log)
    rep = {"example": example, "env": env, "date": time.strftime("%Y-%m-%d %H:%M"), "verino": git_commit(),
           "port": port, "seconds": round(seconds), "log_lines": len(log.splitlines()), "checks": checks,
           "manual": manual, "drivers": spec.get("drivers", []),
           "passed": all(c["ok"] for c in checks) and all(m["confirmed"] for m in manual)}
    script = i2c_script(log)
    if script:
        f = out_dir / f"i2c-{env}.txt"
        f.write_text(script)
        rep["trace"], rep["trace_lines"] = str(f), script.count("\n")
    (out_dir / "report.json").write_text(json.dumps(rep, indent=1) + "\n")
    (out_dir / "TEST_REPORT.md").write_text(report_md(rep))
    return rep


def ask_manual(spec: dict, interactive: bool) -> list[dict]:
    out = []
    for text in spec.get("manual", []):
        ok = False
        if interactive:
            ok = input(f"hwcheck: {text} [y/n] ").strip().lower().startswith("y")
        out.append({"text": text, "confirmed": ok})
    return out


# ------------------------------------------------------------------ running on a board

def serial_module():
    try:
        import serial  # noqa: F401
        import serial.tools.list_ports  # noqa: F401
        return serial
    except ImportError:
        penv = Path.home() / ".platformio" / "penv" / "bin" / "python"
        raise SystemExit("hwcheck: pyserial is missing. Run with PlatformIO's Python "
                         f"({penv} tools/hwcheck.py ...) or `pip install pyserial`.")


def pick_port(serial, given: str | None) -> str:
    if given:
        return given
    ports = [p for p in serial.tools.list_ports.comports() if p.vid is not None]
    if len(ports) == 1:
        return ports[0].device
    names = ", ".join(p.device for p in ports) or "none"
    raise SystemExit(f"hwcheck: cannot choose the serial port (USB ports: {names}); pass --port")


def capture(serial, port: str, seconds: float, spec: dict, reset: bool) -> str:
    """Read the port; show prompts after the first expected reading; return the text."""
    prompts = [e for e in spec.get("expect", []) if e.get("prompt")]
    first = next((re.compile(e["line"]) for e in spec.get("expect", []) if e.get("min_count", 1) > 1), None)
    log, started, asked = [], time.time(), False
    with serial.Serial(port, 115200, timeout=0.2) as s:
        if reset:   # ESP32 boards: EN through RTS, like esptool; the boot banner is then in the log
            s.dtr = False
            s.rts = True
            time.sleep(0.1)
            s.rts = False
        buf = b""
        while time.time() - started < seconds:
            buf += s.read(512)
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode("utf-8", "replace").rstrip("\r")
                log.append(line)
                print(f"  | {line}")
                if not asked and (first is None or first.search(line)):
                    for p in prompts:
                        print(f"\nhwcheck: {p['prompt']}\n")
                    asked = True
    return "\n".join(log) + "\n"


def upload(project: Path, env: str, trace: bool) -> None:
    e = dict(os.environ)
    if trace:
        e["PLATFORMIO_BUILD_FLAGS"] = (e.get("PLATFORMIO_BUILD_FLAGS", "") + " -DVR_I2C_TRACE").strip()
    r = subprocess.run(["pio", "run", "-d", str(project), "-e", env, "-t", "upload"], env=e)
    if r.returncode:
        raise SystemExit("hwcheck: upload failed (board connected? boot mode? see the output above)")


# ------------------------------------------------------------------ promote

def promote(report: Path, drivers_repo: Path, confirm: bool) -> list[str]:
    rep = json.loads(report.read_text())
    if not rep["passed"]:
        raise SystemExit("hwcheck: the report did not pass; nothing promoted")
    if not confirm:
        raise SystemExit("hwcheck: add --confirm to state that you watched this run on the board")
    done = []
    for d in rep["drivers"]:
        f = drivers_repo / "drivers" / d / "library.json"
        m = json.loads(f.read_text())
        v = m["verino"]
        order = ["ported", "build", "sim", "hardware", "rig"]
        if order.index(v.get("level", "ported")) < order.index("hardware"):
            v["level"] = "hardware"
        entry = {"board": rep["env"], "date": rep["date"][:10], "verino": rep["verino"], "example": rep["example"]}
        if entry not in v.setdefault("hardware", []):
            v["hardware"].append(entry)
        f.write_text(json.dumps(m, indent=2) + "\n")
        done.append(d)
    return done


# ------------------------------------------------------------------ simulator level (Simora)

def promote_sim(project: Path, reports: list[Path], drivers_repo: Path, only: list[str]) -> list[str]:
    """Raise the drivers named in <project>/hwcheck.yaml to `sim` from Simora report.json files (format 1).
    Every report must have passed with no failed step and name its engine. No confirmation is asked:
    the simulator run is the evidence, and `sim` is below `hardware`."""
    spec = load_spec(project)
    known = spec.get("drivers", [])
    unknown = [d for d in only if d not in known]
    if not only or unknown:
        raise SystemExit("hwcheck: name the drivers the scenario exercises with --driver, from "
                         f"{project.name}/hwcheck.yaml ({', '.join(known) or 'none'})"
                         + (f"; not listed: {', '.join(unknown)}" if unknown else ""))
    drivers = only
    entries = []
    for f in reports:
        rep = json.loads(f.read_text())
        if rep.get("format") != 1 or "simora" not in rep:
            raise SystemExit(f"hwcheck: {f} is not a Simora report (format 1)")
        bad = [x["step"] for x in rep.get("steps", []) if x["result"] == "fail"]
        if rep.get("result") != "pass" or bad or not rep.get("engine"):
            raise SystemExit(f"hwcheck: {f} did not pass cleanly (result {rep.get('result')}"
                             f"{', failed: ' + '; '.join(bad) if bad else ''}); nothing promoted")
        entries.append({"engine": rep["engine"].split(",")[0].strip(), "board": rep.get("board"),
                        "scenario": Path(rep["scenario"]).name, "simora": rep["simora"],
                        "models": rep.get("models", {}), "example": spec.get("name", project.name),
                        "verino": git_commit(), "date": time.strftime("%Y-%m-%d")})
    if not entries:
        raise SystemExit("hwcheck: give at least one report")
    done = []
    for d in drivers:
        f = drivers_repo / "drivers" / d / "library.json"
        m = json.loads(f.read_text())
        v = m["verino"]
        order = ["ported", "build", "sim", "hardware", "rig"]
        if order.index(v.get("level", "ported")) < order.index("sim"):
            v["level"] = "sim"
        have = v.setdefault("sim", [])
        key = ("engine", "board", "scenario", "simora")
        for e in entries:   # a newer run of the same scenario replaces the record (model versions, date, commit)
            same = [i for i, x in enumerate(have) if all(x.get(k) == e[k] for k in key)]
            if same:
                have[same[0]] = e
            else:
                have.append(e)
        f.write_text(json.dumps(m, indent=2) + "\n")
        done.append(d)
    return done


# ------------------------------------------------------------------ CLI

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("project"); r.add_argument("-e", "--env", required=True)
    r.add_argument("--port"); r.add_argument("--seconds", type=float)
    r.add_argument("--trace", action="store_true", help="build with -DVR_I2C_TRACE and save the I2C replay script")
    r.add_argument("--no-upload", action="store_true"); r.add_argument("--no-reset", action="store_true")
    r.add_argument("--out", help="report folder (default: <project>/hwcheck-out/<env>)")
    c = sub.add_parser("check")
    c.add_argument("project"); c.add_argument("log"); c.add_argument("-e", "--env", default="unknown")
    c.add_argument("--out")
    p = sub.add_parser("promote")
    p.add_argument("report"); p.add_argument("--drivers", required=True); p.add_argument("--confirm", action="store_true")
    q = sub.add_parser("sim", help="raise drivers to the sim level from Simora report.json files")
    q.add_argument("project"); q.add_argument("reports", nargs="+"); q.add_argument("--drivers", required=True)
    q.add_argument("--driver", action="append", default=[], help="a driver the scenario exercises (repeat)")
    a = ap.parse_args(argv)

    if a.cmd == "sim":
        done = promote_sim(Path(a.project).resolve(), [Path(x) for x in a.reports], Path(a.drivers), a.driver)
        print(f"hwcheck: sim level for {', '.join(done)}; now run tools/drivers.py index {a.drivers}")
        return 0
    if a.cmd == "promote":
        done = promote(Path(a.report), Path(a.drivers), a.confirm)
        print(f"hwcheck: hardware level for {', '.join(done)}; now run tools/drivers.py index {a.drivers}")
        return 0
    project = Path(a.project).resolve()
    spec = load_spec(project)
    out = Path(a.out) if a.out else project / "hwcheck-out" / a.env
    if a.cmd == "check":
        rep = finish(spec, Path(a.log).read_text(errors="replace"), spec.get("name", project.name), a.env, out,
                     None, [{"text": t, "confirmed": False} for t in spec.get("manual", [])], 0)
    else:
        serial = serial_module()
        port = pick_port(serial, a.port)
        if not a.no_upload:
            upload(project, a.env, a.trace)
        seconds = a.seconds or spec.get("seconds", 20)
        print(f"hwcheck: reading {port} for {seconds:g} s")
        t0 = time.time()
        log = capture(serial, port, seconds, spec, reset=not a.no_reset and a.env.startswith("esp"))
        manual = ask_manual(spec, sys.stdin.isatty())
        rep = finish(spec, log, spec.get("name", project.name), a.env, out, port, manual, time.time() - t0)
    print((out / "TEST_REPORT.md").read_text())
    return 0 if rep["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
