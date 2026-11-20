"""library.json export: an installed Verino (from the registry or a git URL, not a symlink) must carry every
file its tools read at build time. Found in the phase B review: chipdata/espressif/*.yaml had been left out,
so the pin solver could not run from an installed library."""
import fnmatch
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def exported(rel: str) -> bool:
    excl = json.loads((ROOT / "library.json").read_text()).get("export", {}).get("exclude", [])
    return not any(fnmatch.fnmatch(rel, pat) or rel == pat or rel.startswith(pat.rstrip("/") + "/") for pat in excl)


def test_tool_data_is_exported():
    need = ["tools/pins.py", "tools/pinpicker.py", "tools/pinpicker.html", "tools/verino_pre.py", "tools/drivers.py",
            "tools/ioc.py", "chipdata/families.json", "src/arduino/Arduino.h", "src/arduino_compat.cpp"]
    need += [str(p.relative_to(ROOT)) for p in (ROOT / "chipdata").rglob("*") if p.is_file()]
    missing = [f for f in need if (ROOT / f).exists() and not exported(f)]
    assert not missing, f"left out of the library export: {missing}"
    assert any(f.startswith("chipdata/espressif/") and f.endswith(".yaml") for f in need)


def test_development_folders_stay_out():
    for f in ("tests/test_pins.py", "docs/STATUS.md", "bench/size/run.py"):
        assert not exported(f)
