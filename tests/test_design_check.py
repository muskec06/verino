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
    assert all(design_check.run_check(c)[0] for c in d012["checks"])


def test_template_pre_script_is_the_same_file():
    assert (ROOT / "template/tools/verino_pre.py").read_bytes() == (ROOT / "tools/verino_pre.py").read_bytes()
