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


def pre_functions(*names):
    """Functions of tools/verino_pre.py, which itself runs only inside PlatformIO."""
    import re
    tree = ast.parse((ROOT / "tools" / "verino_pre.py").read_text())
    ns = {"re": re, "Path": Path}
    exec(compile(ast.Module([n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in names], []), "verino_pre", "exec"), ns)
    return [ns[n] for n in names]


def test_freertos_joins_the_build_only_when_the_project_includes_it(tmp_path):
    uses_rtos, rtos_header = pre_functions("uses_rtos", "rtos_header")

    class Env:
        want = "auto"

        def GetProjectOption(self, _name, _default):
            return self.want

        def subst(self, s):
            return s.replace("$PROJECT_SRC_DIR", str(tmp_path / "src")).replace("$PROJECT_INCLUDE_DIR", str(tmp_path / "include"))

    env = Env()
    assert not uses_rtos(env)   # no directories at all
    (tmp_path / "src").mkdir()
    app = tmp_path / "src" / "app.cpp"
    app.write_text("#include <verino.h>\n// #include <verino_rtos.h>\n")
    assert not uses_rtos(env)
    app.write_text('#include <verino.h>\n  #  include "verino_rtos.h"\n')
    assert uses_rtos(env)
    env.want = "no"
    assert not uses_rtos(env)
    app.write_text("")
    env.want = "yes"
    assert uses_rtos(env)
    assert "VR_RTOS_KERNEL 1" in rtos_header(True, "cortex-m4") and "VR_CORTEX_M7" not in rtos_header(True, "cortex-m4")
    assert "VR_RTOS_KERNEL 0" in rtos_header(False, "cortex-m7") and "VR_CORTEX_M7 1" in rtos_header(False, "cortex-m7")
