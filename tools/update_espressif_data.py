#!/usr/bin/env python3
"""Copy esp-gpio-tool target YAML files into chipdata/espressif (no network access here)."""
import shutil, subprocess, sys
from pathlib import Path

src = Path(sys.argv[1]) if len(sys.argv) > 1 else sys.exit("usage: update_espressif_data.py <esp-gpio-tool checkout>")
dst = Path(__file__).resolve().parent.parent / "chipdata" / "espressif"
for f in sorted((src / "esp_gpio_tool_cli" / "targets").glob("*.yaml")):
    shutil.copy2(f, dst / f.name)
shutil.copy2(src / "LICENSE", dst / "LICENSE")
rev = subprocess.run(["git", "-C", str(src), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
(dst / "UPSTREAM_COMMIT").write_text(rev + "\n")
print(f"copied targets at {rev or 'unknown revision'}")
