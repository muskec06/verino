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
