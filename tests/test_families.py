"""chipdata/families.json and the fallback copy inside tools/verino_pre.py must agree."""
import ast
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def strip(d):
    if isinstance(d, dict):
        return {k: strip(v) for k, v in d.items() if not k.startswith("_")}
    return d


def fallback():
    tree = ast.parse((ROOT / "tools" / "verino_pre.py").read_text())
    for node in tree.body:
        if isinstance(node, ast.Assign) and getattr(node.targets[0], "id", "") == "FALLBACK":
            return ast.literal_eval(node.value)
    raise AssertionError("FALLBACK not found")


def test_fallback_equals_families_json():
    data = strip(json.loads((ROOT / "chipdata" / "families.json").read_text())["stm32"])
    data.pop("toolchain")
    assert fallback() == data


def test_every_standalone_line_has_an_af_table():
    data = json.loads((ROOT / "chipdata" / "families.json").read_text())["stm32"]["standalone"]
    for line, v in data.items():
        if not line.startswith("_"):
            assert (ROOT / "src" / "backends" / f"stm32_af_{v['af']}.h").is_file(), line
