"""tools/drivers.py: index, the four mandatory rules, fetch with local-change protection, sync."""
import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import drivers  # noqa: E402


def make_driver(repo: Path, name="foo", licence="MIT", body="int x;", **verino):
    d = repo / "drivers" / name
    (d / "src").mkdir(parents=True)
    (d / "examples" / "basic").mkdir(parents=True)
    (d / "src" / f"{name}.cpp").write_text(body)
    (d / "examples" / "basic" / "app.cpp").write_text("// example")
    v = {"level": "build", "bus": "i2c", "i2c_addresses": ["0x10"], "io_voltage": "3.3", "chips": [name.upper()]}
    v["uses"] = []
    v.update(verino)
    (d / "library.json").write_text(json.dumps({
        "name": f"verino-{name}", "version": "1.0.0", "description": f"{name} sensor", "license": licence,
        "keywords": ["sensor"], "dependencies": [{"name": "verino"}], "verino": v}))
    return d


@pytest.fixture
def repo(tmp_path):
    r = tmp_path / "repo"
    make_driver(r)
    (r / "index.json").write_text(drivers.index_text(r))
    return r


def test_index_lists_manifest_fields(repo):
    idx = drivers.build_index(repo)
    (d,) = idx["drivers"]
    assert d["name"] == "foo" and d["package"] == "verino-foo" and d["chips"] == ["FOO"]
    assert d["i2c_addresses"] == ["0x10"] and d["path"] == "drivers/foo"


def test_check_passes_and_finds_stale_index(repo):
    assert drivers.check_repo(repo) == []
    make_driver(repo, "bar")
    assert any("index.json is out of date" in e for e in drivers.check_repo(repo))


@pytest.mark.parametrize("change, expect", [
    (dict(licence="GPL-3.0"), "not permissive"),
    (dict(body="void f() { esp_restart(); }"), "calls the SDK directly"),
    (dict(body="void f() { HAL_Delay(1); }"), "calls the SDK directly"),
    (dict(level="tested"), "is not one of"),
    (dict(i2c_addresses=[]), "i2c_addresses"),
    (dict(licence="MIT AND BSD-3-Clause"), "LICENSE file"),
])
def test_rules(tmp_path, change, expect):
    make_driver(tmp_path, **change)
    errs = drivers.check_driver(tmp_path / "drivers" / "foo")
    assert any(expect in e for e in errs), errs


def test_sdk_calls_allowed_in_vendored_code_and_sdk_drivers(tmp_path):
    d = make_driver(tmp_path, "a", body="void f() { HAL_Delay(1); }", sdk="stm32cube")
    assert drivers.check_driver(d) == []
    d = make_driver(tmp_path, "b", vendored=["src/vendor"])
    (d / "src" / "vendor").mkdir()
    (d / "src" / "vendor" / "x.c").write_text("void g(void) { HAL_Delay(1); }")
    assert any("LICENSE and UPSTREAM_COMMIT" in e for e in drivers.check_driver(d))
    (d / "src" / "vendor" / "LICENSE").write_text("BSD")
    (d / "src" / "vendor" / "UPSTREAM_COMMIT").write_text("abc")
    assert drivers.check_driver(d) == []


def test_example_is_required(tmp_path):
    d = make_driver(tmp_path)
    (d / "examples" / "basic" / "app.cpp").unlink()
    assert any("examples/basic" in e for e in drivers.check_driver(d))


def test_fetch_stamps_and_protects_local_changes(repo, tmp_path):
    lib, idx = tmp_path / "lib", drivers.load_index(repo)
    assert "-> " in drivers.fetch(repo, idx, "foo", lib, False, False)
    stamp = json.loads((lib / "foo" / ".verino-driver.json").read_text())
    assert stamp["version"] == "1.0.0" and "src/foo.cpp" in stamp["files"]
    assert "up to date" in drivers.fetch(repo, idx, "foo", lib, False, False)
    (lib / "foo" / "src" / "foo.cpp").write_text("int x = 1;  // project fix")
    with pytest.raises(drivers.Error, match="changed locally"):
        drivers.fetch(repo, idx, "foo", lib, False, False)
    drivers.fetch(repo, idx, "foo", lib, True, False)
    assert (lib / "foo" / "src" / "foo.cpp").read_text() == "int x;"


def test_fetch_refuses_hand_made_folder_and_unknown_name(repo, tmp_path):
    lib, idx = tmp_path / "lib", drivers.load_index(repo)
    (lib / "foo").mkdir(parents=True)
    with pytest.raises(drivers.Error, match="not fetched by this tool"):
        drivers.fetch(repo, idx, "foo", lib, False, False)
    with pytest.raises(drivers.Error, match="no driver named"):
        drivers.fetch(repo, idx, "nope", lib, False, False)


def test_fetch_licence_gate(tmp_path):
    r = tmp_path / "repo"
    make_driver(r, licence="LGPL-2.1")
    (r / "index.json").write_text(drivers.index_text(r))
    with pytest.raises(drivers.Error, match="ask the user"):
        drivers.fetch(r, drivers.load_index(r), "foo", tmp_path / "lib", False, False)
    drivers.fetch(r, drivers.load_index(r), "foo", tmp_path / "lib", False, True)


def test_sync_and_missing_from_brief(repo, tmp_path):
    p = tmp_path / "proj"
    p.mkdir()
    (p / "verino.yaml").write_text("project: x\nboard: esp32dev\ndrivers: [foo]\npins: []\n")
    assert drivers.missing(p) == ["foo"]
    assert drivers.main(["--repo", str(repo), "sync", "--project", str(p)]) == 0
    assert drivers.missing(p) == []


def test_devices_name_their_drivers(repo, tmp_path, capsys):
    p = tmp_path / "proj"
    (p / "lib" / "mine").mkdir(parents=True)
    brief = p / "verino.yaml"
    brief.write_text("project: x\nboard: esp32dev\ndevices:\n  - {name: a, driver: foo}\n  - {name: b, driver: foo}\n"
                     "  - {name: c, driver: mine}\n  - {name: d, driver: other}\n")
    assert drivers.brief_drivers(brief) == ([], ["foo", "mine", "other"])
    assert drivers.missing(p) == []                       # the build goes on: other may come from platformio.ini
    assert "foo" in drivers.missing(p, devices=True)
    assert drivers.main(["--repo", str(repo), "sync", "--project", str(p)]) == 0
    out = capsys.readouterr().out
    assert "mine: lib/mine is the project's own" in out and "other: not in verino-drivers" in out
    assert (p / "lib" / "foo" / drivers.STAMP).is_file() and "foo" not in drivers.missing(p, devices=True)
    brief.write_text(brief.read_text() + "drivers: [foo]\n")
    assert drivers.brief_drivers(brief) == (["foo"], ["mine", "other"])


def test_devices_without_yaml(tmp_path, monkeypatch):   # PlatformIO's Python before the solver installed pyyaml
    monkeypatch.setitem(sys.modules, "yaml", None)
    f = tmp_path / "verino.yaml"
    f.write_text("devices:\n  - {name: a, driver: foo}   # driver: no\n  - name: b\n    driver: bar-x\n  # - {name: c, driver: old}\n")
    assert drivers.brief_drivers(f) == ([], ["foo", "bar-x"])


def test_search_and_list(repo, capsys):
    assert drivers.main(["--repo", str(repo), "search", "0x10"]) == 0
    assert "foo" in capsys.readouterr().out
    assert drivers.main(["--repo", str(repo), "search", "lidar"]) == 1


def test_requires_and_support_kind(tmp_path):
    r = tmp_path / "repo"
    sup = make_driver(r, "common", kind="support", chips=None)
    m = json.loads((sup / "library.json").read_text())
    del m["verino"]["chips"]
    (sup / "library.json").write_text(json.dumps(m))
    (sup / "examples" / "basic" / "app.cpp").unlink()
    d = make_driver(r, "foo", requires=["common"])
    assert any("add verino-common to dependencies" in e for e in drivers.check_driver(d))
    m = json.loads((d / "library.json").read_text())
    m["dependencies"].append({"name": "verino-common"})
    (d / "library.json").write_text(json.dumps(m))
    (r / "index.json").write_text(drivers.index_text(r))
    assert drivers.check_repo(r) == []
    out = drivers.fetch(r, drivers.load_index(r), "foo", tmp_path / "lib", False, False)
    assert out.index("common") < out.index("foo ")
    assert (tmp_path / "lib" / "common" / ".verino-driver.json").is_file()
    p = tmp_path / "proj"
    (p / "lib").mkdir(parents=True)
    (p / "verino.yaml").write_text("drivers: [foo]\n")
    drivers.fetch(r, drivers.load_index(r), "foo", p / "lib", False, False)
    assert drivers.missing(p) == []
    import shutil
    shutil.rmtree(p / "lib" / "common")
    assert drivers.missing(p) == ["common"]
    assert any("requires nope" in e for e in drivers.check_driver(make_driver(r, "bar", requires=["nope"])))


# ---- what a driver needs (docs/changes/0038)

HEADER = """#include <verino.h>
// vr::NoIrq in a comment and "vr::Uart" in a string need nothing
class Foo {
 public:
  Foo(vr::Spi& bus, vr::PinId cs, vr::PinId busy, vr::PinId reset = vr::kNoPin) : dev_(bus, cs, vr::mhz(4)), busy_(busy, vr::Input) {}
  void go() { vr::delay_us(5); const char* s = "vr::Uart"; }
  static bool probe(vr::PinId other);
};
"""
PINS = {"cs": "spi_cs", "busy": "input", "reset": {"role": "output", "optional": True}}


def spi_driver(tmp_path, header=HEADER, uses=("delay", "pin", "spi"), pins=PINS):
    d = make_driver(tmp_path, bus="spi", uses=list(uses), pins=pins)
    (d / "src" / "foo.h").write_text(header)
    return d


def test_needs_are_read_from_the_source(tmp_path):
    d = spi_driver(tmp_path)
    assert drivers.uses_of(d) == (["delay", "pin", "spi"], [])
    assert drivers.constructor_pins(d) == {"cs": False, "busy": False, "reset": True}
    assert drivers.check_driver(d) == []


@pytest.mark.parametrize("change, expect", [
    (dict(uses=("spi",)), "drivers.py needs"),
    (dict(uses=("delay", "log", "pin", "spi")), "drivers.py needs"),
    (dict(header=HEADER.replace("vr::delay_us(5)", "vr::warp(5)")), "vr::warp is not in SURFACES"),
    (dict(header=HEADER + "using namespace vr;"), "written with vr::"),
    (dict(pins={k: v for k, v in PINS.items() if k != "busy"}), "the constructor takes cs, busy, reset"),
    (dict(pins={**PINS, "dio1": "input"}), "the constructor takes cs, busy, reset"),
    (dict(pins={**PINS, "busy": "listen"}), "role 'listen' is not one of"),
    (dict(pins={**PINS, "busy": "spi_miso"}), "role 'spi_miso' is not one of"),
    (dict(pins={**PINS, "reset": "output"}), "reset is optional"),
    (dict(pins={**PINS, "busy": {"role": "input", "optional": True}}), "busy is not optional"),
    (dict(pins={**PINS, "cs": "output"}), "names its chip select"),
])
def test_rules_of_needs(tmp_path, change, expect):
    errs = drivers.check_driver(spi_driver(tmp_path, **change))
    assert any(expect in e for e in errs), errs


def test_a_missing_uses_is_refused_and_written(repo):
    f = repo / "drivers" / "foo" / "library.json"
    m = json.loads(f.read_text())
    del m["verino"]["uses"]
    f.write_text(json.dumps(m))
    (repo / "drivers" / "foo" / "src" / "foo.cpp").write_text("void f() { vr::log::error(\"x\"); }")
    assert any("drivers.py needs" in e for e in drivers.check_driver(repo / "drivers" / "foo"))
    assert drivers.write_needs(repo) == ["foo"] and drivers.write_needs(repo) == []
    assert drivers.manifest(repo / "drivers" / "foo")["verino"]["uses"] == ["log"]
    assert drivers.main(["index", str(repo)]) == 0 and drivers.check_repo(repo) == []
    assert drivers.build_index(repo)["drivers"][0]["uses"] == ["log"]


def test_needs_follow_requires_and_the_arduino_layer(tmp_path):
    base = make_driver(tmp_path, "base", body="void f(vr::I2c& b) { vr::delay_ms(1); }", kind="support")
    top = make_driver(tmp_path, "top", body="#include <Arduino.h>\nuint32_t f() { return vr::millis(); }", requires=["base"])
    assert drivers.uses_of(base)[0] == ["delay", "i2c"]
    assert drivers.uses_of(top)[0] == ["arduino", "clock", "delay", "i2c"]


def test_a_pin_that_another_constructor_does_without_is_optional(tmp_path):
    d = make_driver(tmp_path)
    (d / "src" / "foo.h").write_text("class A { public: A(vr::PinId a, vr::PinId b, const vr::Pin* irq = nullptr); };\n"
                                     "class B { public: explicit B(vr::PinId a); };")
    assert drivers.constructor_pins(d) == {"a": False, "b": True, "irq": True}


def test_pin_roles_are_those_of_the_solver():
    import pins
    assert set(drivers.PIN_ROLES) == pins.ROLES - set(pins.BUS_ROLES)


def test_the_names_of_core_in_the_table_exist():
    core = "".join(p.read_text() for p in (Path(drivers.__file__).resolve().parents[1] / "src").glob("*.h"))
    import re
    assert [n for n in drivers.SURFACES if not re.search(rf"\b{n}\b", core)] == []
