"""tools/harvest.py offline: licence detection, ranking, choice, plan output (no network)."""
import gzip
import io
import json
import sys
import zipfile
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import harvest  # noqa: E402

MIT = "Permission is hereby granted, free of charge, to any person obtaining a copy"
BSD3 = "Redistribution and use in source and binary forms ... Neither the name of the copyright holder"


@pytest.mark.parametrize("files, expect", [
    ({"LICENSE": MIT}, "MIT"),
    ({"license.txt": BSD3}, "BSD-3-Clause"),
    ({"LICENSE": "GNU LESSER GENERAL PUBLIC LICENSE Version 2.1"}, "LGPL"),
    ({"LICENSE": "GNU GENERAL PUBLIC LICENSE Version 3"}, "GPL"),
    ({"library.json": json.dumps({"license": "Apache-2.0"})}, "Apache-2.0"),
    ({"src/x.h": "/* Written by X. BSD license, all text above must be included */"}, "BSD-2-Clause"),
    ({"README.md": "Released under the MIT License"}, "MIT? (README only)"),
    ({"src/x.cpp": "int x;"}, "unknown"),
    ({"LICENSE": MIT, "src/vendor/api.c": "/* GNU General Public License v2 */"}, "GPL (in api.c)"),
])
def test_licence(files, expect):
    assert harvest.licence_of_files(files)[0] == expect


def test_read_zip_keeps_licence_and_sources():
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr("Lib-1.0/LICENSE", MIT)
        z.writestr("Lib-1.0/src/lib.h", "// x")
        z.writestr("Lib-1.0/examples/a.png", "png")
    files = harvest.read_zip(b.getvalue())
    assert set(files) == {"LICENSE", "src/lib.h"}


CHIPS = [{"name": "INA219", "bus": "i2c", "match": "INA219"},
         {"name": "BH1750", "bus": "i2c", "match": "BH1750"},
         {"name": "A", "bus": "i2c", "match": "AAA1"}, {"name": "B", "bus": "i2c", "match": "BBB1"},
         {"name": "C", "bus": "i2c", "match": "CCC1"}]


def lib(name, author, sentence="", deps=(), version="1.0.0"):
    return {"name": name, "author": author, "maintainer": "", "version": version, "sentence": sentence,
            "paragraph": "", "url": f"https://x/{name}.zip", "archiveFileName": f"{name}.zip",
            "repository": "", "dependencies": [{"name": d} for d in deps]}


LIBS = {l["name"]: l for l in [
    lib("Adafruit INA219", "Adafruit", deps=["Adafruit BusIO"]),
    lib("INA219_WE", "Wolfgang Ewald"),
    lib("Fork INA219", "Someone, Adafruit"),
    lib("Power meter", "Nobody", sentence="reads an INA219"),
    lib("Sensor zoo", "Bundler", sentence="INA219 BH1750 AAA1 BBB1 CCC1"),
]}


def test_ranking_name_author_bundle_fork():
    c = harvest.candidates(CHIPS[0], LIBS, {}, CHIPS)
    names = [x.name for x in c]
    assert names[:2] == ["Adafruit INA219", "INA219_WE"]
    assert names.index("Fork INA219") > names.index("INA219_WE")    # a fork gets no author bonus
    assert names[-1] == "Sensor zoo"                                 # bundles rank last
    assert next(x for x in c if x.name == "Sensor zoo").score < next(x for x in c if x.name == "Power meter").score


def test_choose_prefers_direct_port_within_margin_and_skips_bad_licences():
    a = harvest.Candidate("A", "Adafruit", "1", "", "", 80, deps=["Adafruit BusIO"], licence="MIT")
    b = harvest.Candidate("B", "x", "1", "", "", 70, licence="MIT")
    c = harvest.Candidate("C", "x", "1", "", "", 50, licence="MIT")
    g = harvest.Candidate("G", "x", "1", "", "", 99, licence="GPL")
    assert harvest.choose([g, a, b]).name == "B"
    assert harvest.choose([g, a, c]).name == "A"
    assert harvest.choose([g]) is None


def test_plan_offline(tmp_path):
    repo = tmp_path / "drivers"
    (repo / "harvest").mkdir(parents=True)
    (repo / "harvest" / "chips.yaml").write_text(
        "chips:\n  - {name: INA219, bus: i2c, match: INA219}\n"
        "  - {name: SHT4x, bus: i2c, match: SHT4x, vendor: https://example/sht4x.git}\n"
        "  - {name: DS18B20, bus: onewire, match: DS18B20}\n")
    index = gzip.compress(json.dumps({"libraries": list(LIBS.values()) + [lib("DS18B20", "x")]}).encode())

    def fetch(url, cache=None, max_age=0):
        if url == harvest.ARDUINO_INDEX:
            return index
        return json.dumps({"items": []}).encode()

    def files(l, fetch):
        return {"LICENSE": "GNU GENERAL PUBLIC LICENSE"} if l["url"].endswith("INA219_WE.zip") else {"LICENSE": MIT}

    p = harvest.plan(repo, fetch=fetch, files=files, vendor=lambda url: ("BSD-3-Clause", "LICENSE"), log=lambda *_: None)
    rows = {r["chip"]: r for r in p["chips"]}
    assert rows["INA219"]["source"] == "Adafruit INA219"             # INA219_WE is GPL in this fixture
    assert "INA219_WE: GPL" in rows["INA219"]["rejected"]
    assert rows["SHT4x"]["source"] == "vendor" and rows["SHT4x"]["path"].startswith("vendor")
    assert rows["DS18B20"]["path"].startswith("wait")
    md = harvest.markdown(p)
    assert "| INA219 | i2c |" in md and "## Not usable (licence)" in md
