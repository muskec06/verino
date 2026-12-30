import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import design_check  # noqa: E402


def test_decision_ids_are_unique_and_well_formed():
    data = yaml.safe_load((ROOT / "docs/design/decisions.yaml").read_text())
    ids = [d["id"] for d in data["decisions"]]
    assert len(ids) == len(set(ids))
    assert all(i.startswith("D-") and len(i) == 5 for i in ids)
    assert all(d["phase"] in "ABCD" for d in data["decisions"])


def test_design_version_matches():
    data = yaml.safe_load((ROOT / "docs/design/decisions.yaml").read_text())
    assert (ROOT / "docs/DESIGN_VERSION").read_text().strip() == data["design_version"]


def test_check_kinds():
    assert design_check.run_check({"file": {"path": "AGENTS.md"}})[0]
    assert not design_check.run_check({"file": {"path": "does/not/exist"}})[0]
    assert design_check.run_check({"grep": {"paths": ["AGENTS.md"], "pattern": "Verino"}})[0]
    assert design_check.run_check({"absent": {"paths": ["AGENTS.md"], "pattern": "zzz-never-zzz"}})[0]


def test_core_forbidden_patterns_hold():
    data = yaml.safe_load((ROOT / "docs/design/decisions.yaml").read_text())
    d012 = next(d for d in data["decisions"] if d["id"] == "D-012")
    # The one known deviation is the Arduino layer's virtual Print (docs/changes/0017): every other file must hold.
    # src/third_party is C from others (FreeRTOS explains malloc in its comments; Verino's configuration switches its heap off).
    allowed = {"src/arduino/Print.h"}
    for c in d012["checks"]:
        arg = c["absent"]
        hits = {str(f.relative_to(ROOT)) for g in arg["paths"] for f in ROOT.glob(g)
                if "third_party" not in f.parts and re.search(arg["pattern"], f.read_text(errors="ignore"))}
        assert hits <= allowed, hits


def test_template_pre_script_is_the_same_file():
    assert (ROOT / "template/tools/verino_pre.py").read_bytes() == (ROOT / "tools/verino_pre.py").read_bytes()


OLD_BUTTON = """#include <verino.h>
#if defined(ESP_PLATFORM)
constexpr vr::PinId kLed = 2, kBtn = 0;
#elif defined(STM32G0) || defined(VR_BOARD_NUCLEO_F401RE)
constexpr vr::PinId kLed = 0 * 16 + 5, kBtn = 2 * 16 + 13;
#endif
"""


def test_an_example_is_one_app_for_every_chip(tmp_path):
    assert design_check.one_app()["state"] == "ok", design_check.one_app()["details"]
    for name in ("button", "net_http"):   # what examples/button was; a network example may
        (tmp_path / "examples" / name / "src").mkdir(parents=True)
        (tmp_path / "examples" / name / "src" / "app.cpp").write_text(OLD_BUTTON)
    row = design_check.one_app(tmp_path)
    assert row["state"] == "fail" and [d.split(":")[1] for d in row["details"]] == ["2", "4", "5"], row
    assert all("button" in d for d in row["details"])
    (tmp_path / "examples/button/src/app.cpp").write_text("#ifndef VR_WIFI_SSID\n#define VR_WIFI_SSID \"x\"\n#endif\n")   # a setting's default is no chip #if
    assert design_check.one_app(tmp_path)["state"] == "ok"


def test_the_exceptions_are_needed():
    """A network example that has lost its chip #if leaves the list."""
    for name in design_check.TWO_WAYS:
        text = (ROOT / "examples" / name / "src" / "app.cpp").read_text()
        assert any(design_check.CHIP_IF.search(x) or design_check.RAW_PIN.search(x) for x in text.splitlines()), name
