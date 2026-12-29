"""Every PlatformIO project of the repository names the version of its platform (change note 0036)."""
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def test_every_platform_has_one_version():
    seen = {}   # symlink://: the platform in tools/platformio, part of this repository
    files = subprocess.run(["git", "ls-files", "*.ini", "tools/ioc.py"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split()
    for f in files:
        for name, version in re.findall(r"^platform\s*=\s*(?!symlink://)([\w-]+)(?:@([\d.]+))?", (ROOT / f).read_text(), re.M):
            seen.setdefault(name, {}).setdefault(version, f)
    assert set(seen) >= {"espressif32", "ststm32", "nordicnrf52", "nxpimxrt", "native"}
    assert {n: v for n, v in seen.items() if len(v) != 1 or "" in v} == {}
