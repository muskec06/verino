#!/usr/bin/env python3
"""Pick ESP32 pins by hand in a local web page (path 2 of the design; path 1 is tools/pins.py solve).

    python tools/pinpicker.py [verino.yaml] [--port 8765] [--no-browser]
    pio run -t pinpicker                     (the same, from a Verino project)

The page shows the board's GPIOs coloured by what they can do (strapping, input only, ADC1 / ADC2,
DAC, reserved for flash or PSRAM) and the pins of verino.yaml on the left. Click a pin entry, then a
GPIO, to lock it; unlocked entries show the solver's choice. Every change is checked by the same rules
as `pins.py solve` (the solver runs with the locked pins as `gpio:`), so the page holds no rules of its
own. Save writes the locks as `gpio:` into verino.yaml (and the board, if changed); the next build
regenerates include/pins.h from it. Standard library only, bound to 127.0.0.1.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import threading
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pins  # noqa: E402

PAGE = Path(__file__).resolve().parent / "pinpicker.html"


def boards() -> list[str]:
    return sorted(p.stem for p in (pins.CHIPDATA / "boards").glob("*.yaml"))


def pin_classes(board: pins.Board) -> list[dict]:
    """Every GPIO of the board with what the page colours it by."""
    out = []
    for n, g in sorted(board.gpio.items()):
        f = g.get("functions", [])
        adc = sorted({int(m.group(1)) for x in f for m in [re.match(r"ADC(\d)_", x)] if m})
        out.append({
            "gpio": n,
            "functions": f,
            "strapping": g.get("strapping") or "",
            "input_only": g.get("is_output") is False,
            "adc": adc,
            "adc_wifi": [u for u in adc if u in board.caps["adc"]["wifi_conflict_units"]],
            "dac": any(x.startswith("DAC") for x in f),
            "reserved": board.blocked.get(n, ""),
            "default_for": [k for k, v in board.prefer.items() if v == n],
        })
    return out


def check(brief: dict, board_name: str, locks: dict[str, int]) -> dict:
    """The solver with the locked pins as gpio: -> every entry's pin, function and notes, or the error."""
    entries = [dict(e) for e in brief.get("pins", [])]
    for e in entries:
        if e.get("gpio") != "onboard":   # the board's own LED or button: the solver finds it, a pick by hand replaces it
            e.pop("gpio", None)
        if e["name"] in locks and locks[e["name"]] is not None:
            e["gpio"] = int(locks[e["name"]])
    try:
        board = pins.load_board(board_name)
        res = pins.solve(board, entries, wifi=bool(brief.get("wifi", False)))
    except SystemExit as e:
        return {"ok": False, "error": str(e)}
    return {"ok": True, "pins": [{"name": a.name, "role": a.role, "gpio": a.gpio, "function": a.function,
                                  "notes": a.notes, "detail": a.detail, "locked": a.name in locks} for a in res]}


def state(path: Path) -> dict:
    brief = yaml.safe_load(path.read_text())
    board = pins.load_board(brief["board"])
    locks = {e["name"]: e["gpio"] for e in brief.get("pins", []) if e.get("gpio") not in (None, "onboard")}
    return {"brief": str(path), "project": brief.get("project", ""), "board": board.name, "chip": board.chip,
            "boards": boards(), "wifi": bool(brief.get("wifi", False)), "entries": brief.get("pins", []),
            "gpios": pin_classes(board), "locks": locks, "result": check(brief, board.name, locks)}


ENTRY = re.compile(r"^(\s*-\s*\{)(.*)(\}\s*(#.*)?)$")


def save(path: Path, board_name: str, locks: dict[str, int]) -> dict:
    """Write the locks as gpio: into verino.yaml. Flow-style entries ({name: led, role: output}) are
    edited in place, so comments and layout stay; other layouts are rewritten by the YAML dumper."""
    brief = yaml.safe_load(path.read_text())
    result = check(brief, board_name, locks)
    if not result["ok"]:
        return result
    lines = path.read_text().splitlines(keepends=True)
    names = {e["name"] for e in brief.get("pins", [])}
    seen = set()
    for i, line in enumerate(lines):
        if re.match(r"^board:\s*", line):
            lines[i] = f"board: {board_name}\n"
            continue
        m = ENTRY.match(line.rstrip("\n"))
        if not m:
            continue
        body = m.group(2)
        nm = re.search(r"\bname:\s*([^,}]+)", body)
        if not nm or nm.group(1).strip() not in names:
            continue
        name = nm.group(1).strip()
        seen.add(name)
        if locks.get(name) is None and re.search(r"\bgpio:\s*onboard\b", body):
            continue
        body = re.sub(r",\s*gpio:\s*[^,}]+", "", body)
        body = re.sub(r"\bgpio:\s*[^,}]+,\s*", "", body)
        if locks.get(name) is not None:
            body = body.rstrip() + f", gpio: {int(locks[name])}"
        lines[i] = m.group(1) + body + m.group(3) + "\n"
    if seen == names:
        path.write_text("".join(lines))
    else:   # block-style entries: rewrite the whole file
        brief["board"] = board_name
        for e in brief.get("pins", []):
            if e.get("gpio") != "onboard":
                e.pop("gpio", None)
            if locks.get(e["name"]) is not None:
                e["gpio"] = int(locks[e["name"]])
        path.write_text(yaml.safe_dump(brief, sort_keys=False))
    return {"ok": True, "saved": str(path), "result": result}


class Handler(BaseHTTPRequestHandler):
    brief: Path
    server_ref: ThreadingHTTPServer

    def log_message(self, *args):   # quiet: the terminal shows only the address and the outcome
        pass

    def reply(self, code: int, body: bytes, kind: str = "application/json") -> None:
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            self.reply(200, PAGE.read_bytes(), "text/html; charset=utf-8")
        elif self.path.startswith("/api/state"):
            board = re.search(r"[?&]board=([\w.-]+)", self.path)
            st = state(self.brief)
            if board and board.group(1) != st["board"] and board.group(1) in st["boards"]:
                b = pins.load_board(board.group(1))
                st.update(board=b.name, chip=b.chip, gpios=pin_classes(b), locks={},
                          result=check(yaml.safe_load(self.brief.read_text()), b.name, {}))
            self.reply(200, json.dumps(st).encode())
        else:
            self.reply(404, b'{"error": "not found"}')

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        req = json.loads(self.rfile.read(n) or b"{}")
        board, locks = req.get("board", ""), req.get("locks", {})
        if board not in boards():
            self.reply(400, json.dumps({"ok": False, "error": f"unknown board {board}"}).encode())
            return
        if self.path == "/api/check":
            self.reply(200, json.dumps(check(yaml.safe_load(self.brief.read_text()), board, locks)).encode())
        elif self.path == "/api/save":
            out = save(self.brief, board, locks)
            self.reply(200, json.dumps(out).encode())
            if out["ok"]:
                print(f"pinpicker: saved {self.brief}")
                threading.Thread(target=self.server_ref.shutdown, daemon=True).start()
        else:
            self.reply(404, b'{"error": "not found"}')


def serve(brief: Path, port: int = 8765, open_browser: bool = True) -> ThreadingHTTPServer:
    handler = type("BriefHandler", (Handler,), {"brief": brief})
    srv = ThreadingHTTPServer(("127.0.0.1", port), handler)
    handler.server_ref = srv
    url = f"http://127.0.0.1:{srv.server_address[1]}/"
    print(f"pinpicker: {url}  (Save writes {brief}; Ctrl+C leaves it unchanged)")
    if open_browser:
        webbrowser.open(url)
    return srv


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="pinpicker.py", description=__doc__.split("\n")[0])
    ap.add_argument("brief", nargs="?", type=Path, default=Path("verino.yaml"))
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    a = ap.parse_args(argv)
    if not a.brief.is_file():
        ap.error(f"{a.brief} not found")
    srv = serve(a.brief.resolve(), a.port, not a.no_browser)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print("pinpicker: stopped, verino.yaml unchanged")
    return 0


if __name__ == "__main__":
    sys.exit(main())
