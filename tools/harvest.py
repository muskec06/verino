#!/usr/bin/env python3
"""Driver harvest: chip list -> Arduino library index + PlatformIO registry -> licence filter ->
one source per chip -> port plan.

    python tools/harvest.py plan ../verino-drivers            writes harvest/plan.json and harvest/PLAN.md
    python tools/harvest.py plan ../verino-drivers --only SHT4x,INA219
    python tools/harvest.py licence path/to/library.zip       what licence a library ships with

Input: <drivers repo>/harvest/chips.yaml (name, bus, match regex, optional vendor C driver).
Sources, in the port-driver search order: the maker's platform-independent C driver (`vendor:`),
then Arduino/PlatformIO libraries. A library is a candidate when its name (strong) or description
(weak) matches the chip. Ranking: name match, maker or well-known author, PlatformIO popularity,
fewer dependencies; libraries that cover many chips at once (bundles) rank low.

The licence is read from the code itself: the top candidates' archives are downloaded and their
LICENSE/COPYING files, library.json/library.properties and header comments are classified. Only
MIT, BSD, Apache-2.0, zlib and ISC pass; anything else or no licence found is listed but never chosen.

Network: downloads.arduino.cc, api.registry.platformio.org, dl.registry.platformio.org, github.com
(vendor drivers, shallow clone). Everything is cached in ~/.cache/verino/harvest (index: one day).
"""
from __future__ import annotations

import argparse
import gzip
import io
import json
import os
import re
import subprocess
import sys
import time
import urllib.parse
import urllib.request
import zipfile
from dataclasses import dataclass, field
from pathlib import Path

CACHE = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache")) / "verino" / "harvest"
ARDUINO_INDEX = "https://downloads.arduino.cc/libraries/library_index.json.gz"
PIO_SEARCH = "https://api.registry.platformio.org/v3/search?query={q}&limit=50"
PERMISSIVE = {"MIT", "BSD-2-Clause", "BSD-3-Clause", "Apache-2.0", "Zlib", "ISC"}
DAY = 24 * 3600

# Makers and authors whose libraries are maintained and widely used (score bonus).
TRUSTED = {
    "adafruit": 20, "sparkfun": 18, "bosch": 25, "stmicroelectronics": 25, "stm32duino": 15, "sensirion": 25,
    "pololu": 18, "rob tillaart": 15, "dfrobot": 10, "seeed": 10, "wolfgang ewald": 12, "claws": 8,
}
COMPAT_DEPS = {"Adafruit BusIO", "Adafruit Unified Sensor", "Adafruit GFX Library"}


# ------------------------------------------------------------------ licence detection

LICENCE_PATTERNS = [   # (SPDX id, regex); first match wins, so the specific ones come first
    ("LGPL", r"GNU (LESSER|LIBRARY) GENERAL PUBLIC LICENSE|\bLGPL"),
    ("GPL", r"GNU GENERAL PUBLIC LICENSE|\bGPL-?[23]|\bGPLv[23]"),
    ("CC-BY-SA", r"Creative Commons Attribution.ShareAlike|CC BY-SA"),
    ("Apache-2.0", r"Apache License,?\s+Version 2\.0|Apache-2\.0"),
    ("MIT", r"Permission is hereby granted, free of charge|\bMIT License\b|SPDX-License-Identifier:\s*MIT\b"),
    ("BSD-3-Clause", r"Neither the name of|BSD[- ]3[- ]Clause|3-clause BSD"),
    ("BSD-2-Clause", r"Redistribution and use in source and binary forms|BSD[- ]2[- ]Clause|\bBSD license\b"),
    ("Zlib", r"This software is provided 'as-is'.*?altered source versions|\bzlib License"),
    ("ISC", r"Permission to use, copy, modify, and/or distribute this software for any purpose"),
    ("Unlicense", r"This is free and unencumbered software released into the public domain"),
]


def classify(text: str) -> str | None:
    for spdx, pat in LICENCE_PATTERNS:
        if re.search(pat, text, re.I | re.S):
            return spdx
    return None


def licence_of_files(files: dict[str, str]) -> tuple[str, str]:
    """(SPDX id or 'unknown', where it was found) from {relative path: text} of one library. A
    copyleft notice in any source file's header wins over the top-level licence (bundled code)."""
    for p, text in sorted(files.items()):
        if p.lower().endswith((".h", ".hpp", ".c", ".cpp")):
            lic = classify(text[:4000])
            if lic in ("GPL", "LGPL", "CC-BY-SA"):
                return f"{lic} (in {Path(p).name})", p
    return _licence_of_files(files)


def _licence_of_files(files: dict[str, str]) -> tuple[str, str]:
    def rank(p):
        n = Path(p).name.lower()
        return (0 if re.match(r"(licen[cs]e|copying)", n) else 1 if n in ("library.json", "library.properties")
                else 3 if n.startswith("readme") else 2, len(p))
    for p in sorted(files, key=rank):
        n = Path(p).name.lower()
        text = files[p]
        if n == "library.json":
            try:
                lic = json.loads(text).get("license")
                if lic:
                    return lic, p
            except ValueError:
                pass
            continue
        if n.endswith((".h", ".hpp", ".c", ".cpp")):
            text = text[:4000]   # the header comment
        elif not (re.match(r"(licen[cs]e|copying|readme)", n) or n == "library.properties"):
            continue
        lic = classify(text)
        if lic:
            if n.startswith("readme"):   # a mention, not a licence text shipped with the code
                return f"{lic}? (README only)", p
            return lic, p
    return "unknown", ""


def read_zip(data: bytes) -> dict[str, str]:
    out = {}
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for i in z.infolist():
            name = i.filename.split("/", 1)[-1]
            low = name.lower()
            if i.is_dir() or i.file_size > 400_000:
                continue
            if re.search(r"(^|/)(licen[cs]e|copying|readme)[^/]*$|library\.(json|properties)$|\.(h|hpp|c|cpp)$", low):
                out[name] = z.read(i).decode("utf-8", "replace")
    return out


# ------------------------------------------------------------------ sources (network, cached)

def http(url: str, cache_name: str | None = None, max_age: float = 30 * DAY) -> bytes:
    if cache_name:
        f = CACHE / cache_name
        if f.is_file() and time.time() - f.stat().st_mtime < max_age:
            return f.read_bytes()
    req = urllib.request.Request(url, headers={"User-Agent": "verino-harvest/1"})
    with urllib.request.urlopen(req, timeout=60) as r:
        data = r.read()
    if cache_name:
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_bytes(data)
    return data


def version_key(v: str):
    return [int(x) if x.isdigit() else -1 for x in re.split(r"[.\-+]", v)]


def arduino_libraries(fetch=http) -> dict[str, dict]:
    """Latest release of every library in the Arduino index, by name."""
    raw = gzip.decompress(fetch(ARDUINO_INDEX, "library_index.json.gz", DAY))
    latest: dict[str, dict] = {}
    for lib in json.loads(raw)["libraries"]:
        cur = latest.get(lib["name"])
        if cur is None or version_key(lib["version"]) > version_key(cur["version"]):
            latest[lib["name"]] = lib
    return latest


def pio_popularity(query: str, fetch=http) -> dict[str, dict]:
    """PlatformIO registry search: library name (lower case) -> rank, stars, owner, licence."""
    url = PIO_SEARCH.format(q=urllib.parse.quote(query))
    data = json.loads(fetch(url, f"pio/{re.sub(r'[^A-Za-z0-9]+', '_', query)}.json", 7 * DAY))
    return {i["name"].lower(): {"rank": i.get("popularity_rank") or 99999, "stars": i.get("stars_count") or 0,
                                "owner": i["owner"]["username"], "license": i.get("license")}
            for i in data.get("items", [])}


def archive_files(lib: dict, fetch=http) -> dict[str, str]:
    return read_zip(fetch(lib["url"], f"zip/{lib['archiveFileName']}"))


def vendor_licence(url: str) -> tuple[str, str]:
    """Shallow clone of a vendor repository (cached) and its licence."""
    dest = CACHE / "vendor" / re.sub(r"[^A-Za-z0-9]+", "_", url)
    if not dest.is_dir():
        dest.parent.mkdir(parents=True, exist_ok=True)
        r = subprocess.run(["git", "clone", "-q", "--depth", "1", url, str(dest)], capture_output=True, text=True)
        if r.returncode:
            return "unreachable", r.stderr.strip()[:200]
    files = {}
    for f in dest.rglob("*"):
        if f.is_file() and ".git" not in f.parts and f.stat().st_size < 400_000 and re.search(
                r"(licen[cs]e|copying|readme)[^/]*$|\.(h|c)$", f.name.lower()):
            files[f.relative_to(dest).as_posix()] = f.read_text(errors="replace")
    return licence_of_files(files)


# ------------------------------------------------------------------ ranking and choice

@dataclass
class Candidate:
    name: str
    author: str
    version: str
    url: str
    repository: str
    score: float
    why: list[str] = field(default_factory=list)
    deps: list[str] = field(default_factory=list)
    licence: str = "not checked"
    licence_file: str = ""


def chip_regex(chip: dict) -> re.Pattern:
    return re.compile(r"(?<![A-Za-z0-9])(" + chip["match"] + r")(?![0-9])", re.I)


def candidates(chip: dict, libs: dict[str, dict], pio: dict[str, dict], all_chips: list[dict]) -> list[Candidate]:
    rx = chip_regex(chip)
    others = [chip_regex(c) for c in all_chips]
    out = []
    for lib in libs.values():
        text = " ".join([lib.get("sentence", ""), lib.get("paragraph", ""), " ".join(lib.get("providesIncludes", []))])
        in_name = bool(rx.search(lib["name"]))
        if not in_name and not rx.search(text):
            continue
        score, why = (40 if in_name else 8), ["name" if in_name else "description"]
        # The first named author counts: forks credit the original ("Devlab, Adafruit", "Adafruit + x").
        who = re.split(r"\s*(?:,|\+|&| and )\s*", lib.get("author", "").strip().lower())
        forked = len(who) > 1
        bonus = 0 if forked else max((v for k, v in TRUSTED.items() if who[0].startswith(k)), default=0)
        if bonus:
            score += bonus; why.append(f"author +{bonus}")
        p = pio.get(lib["name"].lower())
        if p:
            pop = max(0.0, 20 - p["rank"] / 150)
            score += pop + min(p["stars"], 200) / 20
            why.append(f"pio rank {p['rank']}")
        covered = sum(1 for o in others if o.search(lib["name"] + " " + text))
        if covered >= 4:
            score -= 30; why.append(f"bundle of {covered} chips")
        deps = [d["name"] for d in lib.get("dependencies", [])]
        score -= 3 * len(deps)
        out.append(Candidate(lib["name"], lib.get("author", ""), lib["version"], lib["url"],
                             lib.get("repository", ""), round(score, 1), why, deps))
    return sorted(out, key=lambda c: -c.score)


def choose(cands: list[Candidate], margin: float = 15) -> Candidate | None:
    """Best permissive candidate; one that ports without the phase-B compat layer wins when it is
    within `margin` points (a direct port beats a rewrite that only uses the leader as reference)."""
    ok = [c for c in cands if c.licence in PERMISSIVE]
    if not ok:
        return None
    direct = [c for c in ok if not set(c.deps) & COMPAT_DEPS]
    if direct and direct[0].score >= ok[0].score - margin:
        return direct[0]
    return ok[0]


def port_path(chip: dict, c: Candidate | None, vendor_ok: bool) -> str:
    if chip.get("bus") == "onewire":
        return "wait: Core has no 1-Wire bus yet (phase B)"
    if vendor_ok:
        return "vendor: copy the C driver unchanged, write the vr::I2cDevice/SpiDevice wrapper"
    if c is None:
        return "native from the datasheet (no permissive library found)"
    if set(c.deps) & COMPAT_DEPS:
        return f"native from the datasheet, {c.name} as reference (compat path needs the phase-B layer)"
    return f"native: port {c.name} onto the Verino API (keep its notice)"


def plan(repo: Path, only: set[str] | None = None, top: int = 3, fetch=http, vendor=vendor_licence,
         files=archive_files, log=print) -> dict:
    import yaml
    chips = yaml.safe_load((repo / "harvest" / "chips.yaml").read_text())["chips"]
    libs = arduino_libraries(fetch)
    log(f"harvest: {len(libs)} Arduino libraries, {len(chips)} chips")
    rows = []
    for chip in chips:
        if only and chip["name"] not in only:
            continue
        pio = pio_popularity(chip["name"], fetch)
        cands = candidates(chip, libs, pio, chips)
        for c in cands[:top]:
            try:
                c.licence, c.licence_file = licence_of_files(files({"url": c.url, "archiveFileName": Path(c.url).name}, fetch))
            except Exception as e:  # noqa: BLE001  (a broken archive must not stop the plan)
                c.licence, c.licence_file = "unreadable", str(e)[:80]
        vlic = vendor(chip["vendor"]) if chip.get("vendor") else None
        vendor_ok = bool(vlic and vlic[0] in PERMISSIVE)
        chosen = choose(cands[:top])
        rows.append({
            "chip": chip["name"], "bus": chip["bus"], "category": chip.get("category", ""),
            "status": f"in verino-drivers ({chip['have']})" if chip.get("have") else "to port",
            "confidence": "high" if vendor_ok or (chosen and chosen.score >= 55) else "review",
            "vendor": {"url": chip["vendor"], "licence": vlic[0], "file": vlic[1]} if vlic else None,
            "source": ("vendor" if vendor_ok else (chosen.name if chosen else None)),
            "path": port_path(chip, chosen, vendor_ok),
            "candidates": [c.__dict__ for c in cands[:top]],
            "rejected": [f"{c.name}: {c.licence}" for c in cands[:top] if c.licence not in PERMISSIVE],
        })
        log(f"harvest: {chip['name']:<9} -> {rows[-1]['source'] or '-'}")
    return {"generated": time.strftime("%Y-%m-%d"), "chips": rows}


def markdown(p: dict) -> str:
    out = ["# Driver harvest plan", "",
           f"Generated by `tools/harvest.py plan` on {p['generated']} from `harvest/chips.yaml`. Do not edit; "
           "change the chip list or the tool. `plan.json` has every candidate with its score and licence.", "",
           "`review`: weak match or little-used library; read it before porting.", "",
           "| Chip | Bus | Status | Source | Licence | Confidence | Path |", "| --- | --- | --- | --- | --- | --- | --- |"]
    for r in p["chips"]:
        if r["source"] == "vendor":
            src, lic = f"[vendor C driver]({r['vendor']['url']})", r["vendor"]["licence"]
        elif r["source"]:
            c = next(c for c in r["candidates"] if c["name"] == r["source"])
            src, lic = f"{c['name']} {c['version']} ({c['author']})", c["licence"]
        else:
            src, lic = "—", "—"
        out.append(f"| {r['chip']} | {r['bus']} | {r['status']} | {src} | {lic} | {r['confidence']} | {r['path']} |")
    rej = [(r["chip"], x) for r in p["chips"] for x in r["rejected"]]
    if rej:
        out += ["", "## Not usable (licence)", ""] + [f"- {chip}: {x}" for chip, x in rej]
    return "\n".join(out) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("plan"); s.add_argument("repo"); s.add_argument("--only"); s.add_argument("--top", type=int, default=3)
    s = sub.add_parser("licence"); s.add_argument("path")
    a = ap.parse_args(argv)
    if a.cmd == "licence":
        p = Path(a.path)
        files = read_zip(p.read_bytes()) if p.suffix == ".zip" else {
            f.relative_to(p).as_posix(): f.read_text(errors="replace") for f in p.rglob("*") if f.is_file()}
        print("%s (%s)" % licence_of_files(files))
        return 0
    repo = Path(a.repo).resolve()
    p = plan(repo, set(a.only.split(",")) if a.only else None, a.top)
    out = repo / "harvest"
    if a.only:   # a partial run updates only those chips in an existing plan
        old = json.loads((out / "plan.json").read_text()) if (out / "plan.json").is_file() else {"chips": []}
        new = {r["chip"]: r for r in p["chips"]}
        p["chips"] = [new.pop(r["chip"], r) for r in old["chips"]] + list(new.values())
    (out / "plan.json").write_text(json.dumps(p, indent=1) + "\n")
    (out / "PLAN.md").write_text(markdown(p))
    print(f"wrote {out / 'plan.json'} and PLAN.md ({len(p['chips'])} chips)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
