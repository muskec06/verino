#!/usr/bin/env python3
"""Driver catalogue: find drivers in verino-drivers and vendor them into a project's lib/.

    python tools/drivers.py list                     every driver in the index
    python tools/drivers.py search accelerometer     match name, chips, keywords, description, I2C address
    python tools/drivers.py info lis3dh              one driver's manifest
    python tools/drivers.py fetch bme280 ssd1306     copy into ./lib/<name>/ (--dest DIR, --force)
    python tools/drivers.py sync                     fetch what verino.yaml names under `drivers:` and `devices:`
    python tools/drivers.py needs REPO               write what each driver uses of Verino (`uses`) into its library.json
    python tools/drivers.py index REPO               write REPO/index.json from drivers/*/library.json
    python tools/drivers.py check REPO               the four mandatory rules, what each driver needs, and index.json up to date

The repository is taken from --repo PATH, else $VERINO_DRIVERS (a local clone), else a cached
shallow clone of DEFAULT_URL in ~/.cache/verino/drivers (--update pulls it).

A fetched driver gets lib/<name>/.verino-driver.json with its version, source and a hash of every
file. A later fetch refuses to overwrite a copy whose files were changed locally (use --force),
so project-specific fixes are not lost silently.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

DEFAULT_URL = "https://github.com/muskec06/verino-drivers.git"
CACHE = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache")) / "verino" / "drivers"
ALLOWED = {"MIT", "BSD-2-Clause", "BSD-3-Clause", "Apache-2.0", "Zlib", "ISC"}
LEVELS = ["ported", "build", "sim", "hardware", "rig"]
REQUIRED_VERINO = ("level", "bus", "io_voltage", "chips")
STAMP = ".verino-driver.json"
SKIP = {".pio", ".git", "__pycache__", STAMP}


class Error(Exception):
    pass


# ---------------------------------------------------------------- repository

def repo_path(arg: str | None, update: bool = False) -> Path:
    if arg:
        return Path(arg).resolve()
    if os.environ.get("VERINO_DRIVERS"):
        return Path(os.environ["VERINO_DRIVERS"]).resolve()
    if not (CACHE / ".git").is_dir():
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        r = subprocess.run(["git", "clone", "-q", "--depth", "1", DEFAULT_URL, str(CACHE)],
                           capture_output=True, text=True)
        if r.returncode:
            raise Error(f"cannot clone {DEFAULT_URL}: {r.stderr.strip()}\n"
                        "Use --repo PATH or set VERINO_DRIVERS to a local clone.")
    elif update:
        subprocess.run(["git", "-C", str(CACHE), "pull", "-q", "--ff-only"], check=False)
    return CACHE


def source_of(repo: Path) -> dict:
    """Where a fetched copy came from: the remote URL (or path) and the commit."""
    def git(*a):
        r = subprocess.run(["git", "-C", str(repo), *a], capture_output=True, text=True)
        return r.stdout.strip() if r.returncode == 0 else ""
    url = git("remote", "get-url", "origin") or str(repo)
    commit = git("rev-parse", "HEAD")
    dirty = bool(git("status", "--porcelain"))
    return {"repo": url, "commit": commit + ("+dirty" if dirty and commit else "")}


def load_index(repo: Path) -> dict:
    f = repo / "index.json"
    if not f.is_file():
        raise Error(f"{f} not found (is {repo} a verino-drivers clone?)")
    return json.loads(f.read_text())


def find(index: dict, name: str) -> dict:
    for d in index["drivers"]:
        if d["name"] == name:
            return d
    close = [d["name"] for d in index["drivers"] if name.lower() in json.dumps(d).lower()]
    hint = f"; did you mean: {', '.join(close)}" if close else "; `drivers.py search` lists matches"
    raise Error(f"no driver named {name!r} in verino-drivers{hint}")


# ---------------------------------------------------------------- index and rules

def licences(expr: str) -> list[str]:
    return [p for p in re.split(r"\s+(?:AND|OR)\s+|[()]", expr) if p.strip()]


def manifest(drv: Path) -> dict:
    return json.loads((drv / "library.json").read_text())


def entry(drv: Path, repo: Path) -> dict:
    m = manifest(drv)
    v = m.get("verino", {})
    e = {"name": drv.name, "package": m["name"], "version": m["version"],
         "description": m.get("description", ""), "license": m.get("license", ""),
         "keywords": m.get("keywords", []), "path": drv.relative_to(repo).as_posix()}
    e.update({k: v[k] for k in ("kind", "chips", "bus", "i2c_addresses", "io_voltage", "level", "sdk", "requires", "uses", "pins", "size")
              if k in v})
    if m.get("platforms"):
        e["platforms"] = m["platforms"]
    return e


def build_index(repo: Path) -> dict:
    drivers = sorted(p for p in (repo / "drivers").iterdir() if (p / "library.json").is_file())
    return {"version": 1, "drivers": [entry(d, repo) for d in drivers]}


def index_text(repo: Path) -> str:
    return json.dumps(build_index(repo), indent=2) + "\n"


# Rule 2: no SDK calls in a driver unless it says it is for that SDK only.
SDK_CALL = re.compile(r"\b(esp_[a-z0-9_]+|HAL_[A-Za-z0-9_]+|gpio_[a-z_]+|i2c_master_[a-z_]+)\s*\(")


# What a driver needs (docs/changes/0038). `uses`: the parts of Verino Core that its own source names, written by `needs`.
# None: a type, a constant or a helper that needs nothing of the chip.
SURFACES = {
    "I2c": "i2c", "I2cDevice": "i2c",
    "Spi": "spi", "SpiDevice": "spi", "SpiMode": "spi", "SpiMode0": "spi", "SpiMode1": "spi", "SpiMode2": "spi", "SpiMode3": "spi",
    "Uart": "uart",
    "Pin": "pin", "PinMode": "pin", "Output": "pin", "Input": "pin", "InputPullup": "pin", "InputPulldown": "pin", "OpenDrain": "pin",
    "delay_ms": "delay", "delay_us": "delay",
    "millis": "clock", "micros": "clock", "millis64": "clock", "micros64": "clock",
    "NoIrq": "irq.mask", "log": "log",
    "Err": None, "PinId": None, "kNoPin": None, "mhz": None, "khz": None, "format": None, "vformat": None,
}
# The roles of tools/pins.py without the bus lines, which belong to the bus and not to a driver (tests/test_drivers.py holds the two together;
# pins.py needs PyYAML, this tool does not).
PIN_ROLES = ("adc", "counter", "dac", "encoder_a", "encoder_b", "input", "input_irq", "input_pull", "output", "pwm", "spi_cs")
TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', re.S)


def code_of(f: Path) -> str:
    """A source file without its comments and with empty strings."""
    return TOKEN.sub(lambda m: '""' if m[0][0] == '"' else " ", f.read_text(errors="replace"))


def sources(drv: Path) -> list[Path]:
    return [f for f in sorted((drv / "src").rglob("*")) if f.suffix in (".c", ".cpp", ".h", ".hpp")]


def uses_of(drv: Path, _seen: set | None = None) -> tuple[list[str], list[str]]:
    """(the surfaces that the driver and the drivers it requires use, what is wrong)."""
    seen = _seen if _seen is not None else set()
    seen.add(drv.name)
    uses, errs = set(), []
    for f in sources(drv):
        text = code_of(f)
        where = f"{drv.name}: {f.relative_to(drv)}"
        if re.search(r"#\s*include\s*<Arduino\.h>", f.read_text(errors="replace")):
            uses.add("arduino")
        if re.search(r"\busing\s+namespace\s+vr\b|\bnamespace\s+\w+\s*=\s*vr\b", text):
            errs.append(f"{where}: names of Verino are written with vr::, so that `uses` can be read from the source")
        for name in sorted(set(re.findall(r"\bvr\s*::\s*(\w+)", text))):
            if name not in SURFACES:
                errs.append(f"{where}: vr::{name} is not in SURFACES (tools/drivers.py): add it with the part of Core that it needs")
            elif SURFACES[name]:
                uses.add(SURFACES[name])
    for r in manifest(drv).get("verino", {}).get("requires", []):
        if r not in seen and (drv.parent / r / "library.json").is_file():
            more, wrong = uses_of(drv.parent / r, seen)
            uses |= set(more)
            errs += wrong
    return sorted(uses), errs


def constructor_pins(drv: Path) -> dict[str, bool]:
    """The pins that the driver's constructors take: {name: optional}. A pin is optional when its default is vr::kNoPin (or nullptr
    for a vr::Pin of the caller), or when another constructor of the driver does without it."""
    lists = []
    for f in sources(drv):
        if f.suffix not in (".h", ".hpp"):
            continue
        text = code_of(f)
        for cls in dict.fromkeys(re.findall(r"\b(?:class|struct)\s+(\w+)[^;{(]*\{", text)):
            for m in re.finditer(rf"(?<![\w~:.])(?:explicit\s+|constexpr\s+)*\b{cls}\s*\(", text):
                depth, at = 1, m.end()
                while depth and at < len(text):
                    depth += {"(": 1, ")": -1}.get(text[at], 0)
                    at += 1
                pins = {}
                for p in re.finditer(r"\bvr::PinId\s+(\w+)\s*(?:=\s*([\w:]+))?|\bvr::Pin\s*\*\s*(\w+)\s*=\s*nullptr", text[m.end():at - 1]):
                    pins[p[1] or p[3]] = bool(p[3] or p[2])
                if pins:
                    lists.append(pins)
    out = {}
    for pins in sorted(lists, key=len, reverse=True):
        for name, optional in pins.items():
            out[name] = out.get(name, False) or optional or any(name not in other for other in lists)
    return out


def pin_of(value) -> dict:
    """A pin of a manifest as {"role", "optional"}; short form: the role alone."""
    return {"optional": False, **value} if isinstance(value, dict) else {"role": value, "optional": False}


def check_needs(drv: Path, v: dict) -> list[str]:
    where = drv.name
    uses, errs = uses_of(drv)
    if v.get("uses") != uses:
        errs.append(f"{where}: `uses` is {v.get('uses')}, the source uses {uses}: run `python tools/drivers.py needs <repo>`")
    want, have = constructor_pins(drv), v.get("pins", {})
    if set(want) != set(have):
        errs.append(f"{where}: `pins` names {', '.join(have) or 'none'}; the constructor takes {', '.join(want) or 'none'}")
    for name, value in have.items():
        p = pin_of(value)
        if p.get("role") not in PIN_ROLES:
            errs.append(f"{where}: pin {name}: role {p.get('role')!r} is not one of {', '.join(PIN_ROLES)}")
        if name in want and p["optional"] is not want[name]:
            errs.append(f"{where}: pin {name} is {'' if want[name] else 'not '}optional in the constructor")
    if v.get("bus") == "spi" and v.get("kind") != "support" and pin_of(have.get("cs", "")).get("role") != "spi_cs":
        errs.append(f"{where}: an SPI driver names its chip select: `pins` has cs with the role spi_cs")
    return errs


def write_needs(repo: Path) -> list[str]:
    """Writes `uses` of every driver, after `chips`; the names of the manifests that changed."""
    changed = []
    for d in sorted(p for p in (repo / "drivers").iterdir() if (p / "library.json").is_file()):
        m = manifest(d)
        v = m.setdefault("verino", {})
        uses, errs = uses_of(d)
        if errs:
            raise Error("\n".join(errs))
        if v.get("uses") == uses:
            continue
        if "uses" in v:
            v["uses"] = uses
        else:
            at = next((k for k in ("chips", "io_voltage") if k in v), None)
            m["verino"] = {}
            for k, x in v.items():
                m["verino"][k] = x
                if k == at:
                    m["verino"]["uses"] = uses
            m["verino"].setdefault("uses", uses)
        (d / "library.json").write_text(json.dumps(m, indent=2, ensure_ascii=False) + "\n")
        changed.append(d.name)
    return changed


def check_driver(drv: Path) -> list[str]:
    errs, where = [], drv.name
    try:
        m = manifest(drv)
    except (OSError, ValueError) as e:
        return [f"{where}: library.json: {e}"]
    # Rule 1: a PlatformIO library with name, version, licence and a verino section.
    for k in ("name", "version", "license"):
        if not m.get(k):
            errs.append(f"{where}: library.json has no {k}")
    v = m.get("verino", {})
    support = v.get("kind") == "support"   # shared code other drivers require (no chip, no example)
    for k in REQUIRED_VERINO:
        if support and k == "chips":
            continue
        if k not in v:
            errs.append(f"{where}: library.json verino section has no {k}")
    if v.get("level") and v["level"] not in LEVELS:
        errs.append(f"{where}: level {v['level']!r} is not one of {', '.join(LEVELS)}")
    if v.get("bus") == "i2c" and not v.get("i2c_addresses") and not support:
        errs.append(f"{where}: an I2C driver lists its i2c_addresses")
    if not any(d.get("name") == "verino" for d in m.get("dependencies", [])):
        errs.append(f"{where}: library.json does not depend on verino")
    # Rule 2.
    # Unchanged third-party code (verino.vendored) is exempt; so is a driver bound to one SDK
    # (verino.sdk: espidf or stm32cube), which the index shows.
    vendored = [drv / p for p in v.get("vendored", [])]
    if v.get("sdk") not in (None, "espidf", "stm32cube"):
        errs.append(f"{where}: verino.sdk is espidf or stm32cube")
    if not v.get("sdk"):
        for f in sorted((drv / "src").rglob("*")):
            if f.suffix not in (".c", ".cpp", ".h", ".hpp") or any(f.is_relative_to(x) for x in vendored):
                continue
            for n, line in enumerate(f.read_text(errors="replace").splitlines(), 1):
                if SDK_CALL.search(line.split("//")[0]):
                    errs.append(f"{where}: {f.relative_to(drv)}:{n} calls the SDK directly "
                                "(use Verino Core, or set verino.sdk)")
    for x in vendored:
        if not x.exists():
            errs.append(f"{where}: vendored path {x.relative_to(drv)} does not exist")
        elif not ((x / "LICENSE").is_file() and (x / "UPSTREAM_COMMIT").is_file()):
            errs.append(f"{where}: {x.relative_to(drv)} needs its LICENSE and UPSTREAM_COMMIT")
    # Rule 3.
    deps = {d.get("name") for d in m.get("dependencies", [])}
    for r in v.get("requires", []):
        req = drv.parent / r
        if not (req / "library.json").is_file():
            errs.append(f"{where}: requires {r}, which is not in drivers/")
        elif manifest(req)["name"] not in deps:
            errs.append(f"{where}: requires {r}; add {manifest(req)['name']} to dependencies")
    if not support and not list((drv / "examples" / "basic").glob("*.cpp")):
        errs.append(f"{where}: examples/basic/*.cpp is missing")
    # Rule 4: permissive licence, notice kept.
    for lic in licences(m.get("license", "")):
        if lic not in ALLOWED:
            errs.append(f"{where}: licence {lic} is not permissive ({', '.join(sorted(ALLOWED))})")
    if len(licences(m.get("license", ""))) > 1 and not (drv / "LICENSE").is_file():
        errs.append(f"{where}: more than one licence: a LICENSE file says which file has which")
    errs += check_needs(drv, v)
    return errs


def check_repo(repo: Path) -> list[str]:
    errs = []
    for d in sorted((repo / "drivers").iterdir()):
        if d.is_dir():
            errs += check_driver(d)
    names = [d.name for d in (repo / "drivers").iterdir() if d.is_dir()]
    for n in names:
        if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", n):
            errs.append(f"{n}: driver folder names are lower case (a-z, 0-9, -, _)")
    f = repo / "index.json"
    if not f.is_file() or f.read_text() != index_text(repo):
        errs.append("index.json is out of date: run `python tools/drivers.py index <repo>`")
    return errs


# ---------------------------------------------------------------- fetch

def files_of(root: Path) -> dict[str, str]:
    out = {}
    for f in sorted(root.rglob("*")):
        rel = f.relative_to(root)
        if f.is_file() and not (set(rel.parts) & SKIP):
            out[rel.as_posix()] = hashlib.sha256(f.read_bytes()).hexdigest()
    return out


def fetch(repo: Path, index: dict, name: str, dest: Path, force: bool, accept_licence: bool,
          _seen: set | None = None) -> str:
    """Copy one driver and the drivers it requires (verino.requires) into dest."""
    seen = _seen if _seen is not None else set()
    if name in seen:
        return ""
    seen.add(name)
    d = find(index, name)
    lines = [fetch(repo, index, r, dest, force, accept_licence, seen) for r in d.get("requires", [])]
    lines = [x for x in lines if x]
    lines.append(fetch_one(repo, d, name, dest, force, accept_licence))
    return "\n".join(lines)


def fetch_one(repo: Path, d: dict, name: str, dest: Path, force: bool, accept_licence: bool) -> str:
    bad = [x for x in licences(d.get("license", "")) if x not in ALLOWED]
    if bad and not accept_licence:
        raise Error(f"{name}: licence {' AND '.join(bad)} is not MIT/BSD/Apache/zlib; ask the user, "
                    "then fetch again with --accept-licence")
    src, out = repo / d["path"], dest / name
    if out.exists():
        stamp = out / STAMP
        if not stamp.is_file():
            if not force:
                raise Error(f"{out} exists and was not fetched by this tool; move it away or use --force")
        else:
            old = json.loads(stamp.read_text())
            changed = [p for p, h in old.get("files", {}).items()
                       if files_of(out).get(p) != h] + [p for p in files_of(out) if p not in old.get("files", {})]
            if changed and not force:
                raise Error(f"{out} was changed locally ({', '.join(changed[:5])}); "
                            "keep the change (do nothing) or overwrite it with --force")
            if old.get("version") == d["version"] and files_of(src) == old.get("files") and not force:
                return f"{name} {d['version']}: up to date"
        shutil.rmtree(out)
    shutil.copytree(src, out, ignore=shutil.ignore_patterns(*SKIP))
    stamp = {"name": name, "version": d["version"], "license": d.get("license", ""),
             **source_of(repo), "path": d["path"], "files": files_of(out)}
    (out / STAMP).write_text(json.dumps(stamp, indent=2) + "\n")
    level = d.get("level", "?")
    return f"{name} {d['version']} -> {out} (level {level}; licence {d.get('license')})"


def brief_drivers(brief: Path) -> tuple[list[str], list[str]]:
    """(listed, of the devices): the names under `drivers:` of verino.yaml, a plain list (or of {name: ...}), and the other ones that `devices:`
    names. A listed driver has to be in lib/; a device's driver may also be one that verino-drivers does not have (docs/changes/0041)."""
    if not brief.is_file():
        raise Error(f"{brief} not found")
    try:
        import yaml
        data = yaml.safe_load(brief.read_text()) or {}
    except ImportError:   # the pre-script installs pyyaml; this fallback reads a flow list only
        m = re.search(r"^drivers:\s*\[(.*?)\]", brief.read_text(), re.M)
        data = {"drivers": [s.strip() for s in m.group(1).split(",")]} if m else {}
        data["devices"] = [{"driver": n} for n in re.findall(r"^\s*(?:-\s*\{?)?[^#\n]*\bdriver:\s*([\w-]+)", brief.read_text(), re.M)]
    listed = [item["name"] if isinstance(item, dict) else str(item) for item in data.get("drivers") or []]
    used = [str(d["driver"]) for d in data.get("devices") or [] if isinstance(d, dict) and d.get("driver")]
    return listed, [n for n in dict.fromkeys(used) if n not in listed]


def missing(project: Path, devices: bool = False) -> list[str]:
    """Drivers that verino.yaml lists and lib/ does not have, with what they require: the build stops on these.
    devices=True: those that only `devices:` names, which the build tells."""
    brief = project / "verino.yaml"
    if not brief.is_file():
        return []
    want, out = list(brief_drivers(brief)[devices]), []
    while want:
        n = want.pop(0)
        stamp = project / "lib" / n / STAMP
        if not (project / "lib" / n / "library.json").is_file():
            out.append(n)
        elif stamp.is_file():
            lib = json.loads((project / "lib" / n / "library.json").read_text())
            want += [r for r in lib.get("verino", {}).get("requires", []) if r not in out]
    return list(dict.fromkeys(out))


# ---------------------------------------------------------------- CLI

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--repo", help="local verino-drivers clone (default: $VERINO_DRIVERS or a cached clone)")
    ap.add_argument("--update", action="store_true", help="pull the cached clone first")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    s = sub.add_parser("search"); s.add_argument("term")
    s = sub.add_parser("info"); s.add_argument("name")
    for name in ("fetch", "sync"):
        s = sub.add_parser(name)
        if name == "fetch":
            s.add_argument("names", nargs="+")
        else:
            s.add_argument("--project", default=".")
        s.add_argument("--dest", help="target folder (default: <project>/lib)")
        s.add_argument("--force", action="store_true", help="overwrite local changes")
        s.add_argument("--accept-licence", action="store_true", help="the user accepted a non-permissive licence")
    s = sub.add_parser("needs"); s.add_argument("repo")
    s = sub.add_parser("index"); s.add_argument("repo")
    s = sub.add_parser("check"); s.add_argument("repo")
    a = ap.parse_args(argv)
    try:
        if a.cmd == "needs":
            names = write_needs(Path(a.repo).resolve())
            print(f"wrote {', '.join(names)}" if names else "every `uses` is up to date")
            return 0
        if a.cmd == "index":
            repo = Path(a.repo).resolve()
            (repo / "index.json").write_text(index_text(repo))
            print(f"wrote {repo / 'index.json'} ({len(build_index(repo)['drivers'])} drivers)")
            return 0
        if a.cmd == "check":
            errs = check_repo(Path(a.repo).resolve())
            for e in errs:
                print(f"error: {e}")
            print("ok" if not errs else f"{len(errs)} problem(s)")
            return 1 if errs else 0
        repo = repo_path(a.repo, a.update)
        index = load_index(repo)
        if a.cmd == "list":
            for d in index["drivers"]:
                if d.get("kind") == "support":
                    continue
                a = d.get("i2c_addresses", [])
                addr = f"{a[0]}..{a[-1]}" if len(a) > 3 else ",".join(a)
                print(f"{d['name']:<12} {d['version']:<8} {d.get('bus', ''):<5} {addr:<10} {d.get('level', ''):<9} {d['description']}")
        elif a.cmd == "search":
            t = a.term.lower()
            hits = [d for d in index["drivers"] if t in " ".join(
                [d["name"], d["description"], *d.get("chips", []), *d.get("keywords", []),
                 *d.get("i2c_addresses", [])]).lower()]
            for d in hits:
                print(f"{d['name']:<12} {', '.join(d.get('chips', []))}: {d['description']}")
            if not hits:
                print(f"no driver matches {a.term!r}; port one with .claude/skills/port-driver/SKILL.md")
                return 1
        elif a.cmd == "info":
            print(json.dumps(find(index, a.name), indent=2))
        else:
            project = Path(getattr(a, "project", ".")).resolve()
            names, used = (a.names, []) if a.cmd == "fetch" else brief_drivers(project / "verino.yaml")
            dest = Path(a.dest).resolve() if a.dest else project / "lib"
            dest.mkdir(parents=True, exist_ok=True)
            have = {d["name"] for d in index["drivers"]}
            for n in used:
                if (dest / n).is_dir() and not (dest / n / STAMP).is_file():
                    print(f"{n}: lib/{n} is the project's own, left as it is")
                elif n not in have:
                    print(f"{n}: not in verino-drivers; add its library to platformio.ini, or port it with .claude/skills/port-driver/SKILL.md")
                else:
                    names = [*names, n]
            for n in names:
                print(fetch(repo, index, n, dest, a.force, a.accept_licence))
        return 0
    except Error as e:
        print(f"drivers: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
