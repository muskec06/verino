"""tools/hwcheck.py without a board: log evaluation, trace joining, report, promote."""
import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hwcheck  # noqa: E402

SPEC = hwcheck.load_spec(Path(__file__).resolve().parents[1] / "examples" / "weather")

GOOD = """ets Jun  8 2016 00:22:57
[I] VR_SELFTEST SSD1306 PASS
[I] VR_SELFTEST BME280 PASS
""" + "".join(f"[I] T: 2{i}.4 C  H: 41 %  P: 1008.{i} hPa\n" for i in range(6)) + "[I] button: page 1\n"


def by_name(results):
    return {r["name"]: r for r in results}


def test_good_log_passes():
    assert all(r["ok"] for r in hwcheck.evaluate(SPEC, GOOD))


@pytest.mark.parametrize("log, failing", [
    (GOOD.replace("BME280 PASS", "BME280 FAIL"), "BME280 starts"),
    (GOOD.replace("[I] button: page 1\n", ""), "button interrupt reaches the loop"),
    (GOOD.replace("P: 1008.3 hPa", "P: 0.0 hPa"), "plausible readings, once a second"),
    ("\n".join(GOOD.splitlines()[:5]) + "\n[I] button: page 1\n", "plausible readings, once a second"),  # too few readings
    (GOOD + "[E] BME280 read failed\n", "no line matching \\[E\\]"),
    (GOOD + "Guru Meditation Error: Core  1 panic'ed (LoadProhibited)\n", "no line matching Guru Meditation"),
    ("rst:0x10 (RTCWDT_RTC_RESET),boot:0x13\n" + GOOD, "no line matching rst:0x.*(WDT|BROWNOUT)"),
])
def test_failures_are_named(log, failing):
    res = by_name(hwcheck.evaluate(SPEC, log))
    assert not res[failing]["ok"]
    assert sum(not r["ok"] for r in res.values()) == 1


def test_out_of_range_evidence():
    res = by_name(hwcheck.evaluate(SPEC, GOOD.replace("H: 41 %", "H: 3 %", 1)))
    r = res["plausible readings, once a second"]
    assert not r["ok"] and "h=3.0 outside 5..100" in r["evidence"][0]


def test_i2c_script_joins_continuations():
    log = ("[I] VR_I2C W 76 F4 27\r\n[I] T: 1\n[I] VR_I2C W 3C 00 AE D5\n[I] VR_I2C+ 80 A8\n"
           "[I] VR_I2C R 76 F7 > ?8 = nack\n")
    assert hwcheck.i2c_script(log) == "W 76 F4 27\nW 3C 00 AE D5 80 A8\nR 76 F7 > ?8 = nack\n"


def test_report_and_promote(tmp_path):
    log = GOOD + "[I] VR_I2C R 76 D0 > 60\n"
    manual = [{"text": t, "confirmed": True} for t in SPEC["manual"]]
    rep = hwcheck.finish(SPEC, log, "weather", "esp32dev", tmp_path / "out", "/dev/ttyUSB0", manual, 25)
    assert rep["passed"] and rep["trace_lines"] == 1
    md = (tmp_path / "out" / "TEST_REPORT.md").read_text()
    assert "Result: **PASS**" in md and "| BME280 starts | PASS |" in md and "- [x] The LED blinks" in md
    assert (tmp_path / "out" / "i2c-esp32dev.txt").read_text() == "R 76 D0 > 60\n"

    repo = tmp_path / "drivers"
    for d in ("bme280", "ssd1306"):
        (repo / "drivers" / d).mkdir(parents=True)
        (repo / "drivers" / d / "library.json").write_text(json.dumps({"name": d, "verino": {"level": "build"}}))
    with pytest.raises(SystemExit, match="--confirm"):
        hwcheck.promote(tmp_path / "out" / "report.json", repo, False)
    assert hwcheck.promote(tmp_path / "out" / "report.json", repo, True) == ["bme280", "ssd1306"]
    hwcheck.promote(tmp_path / "out" / "report.json", repo, True)   # twice: one entry
    v = json.loads((repo / "drivers" / "bme280" / "library.json").read_text())["verino"]
    assert v["level"] == "hardware" and len(v["hardware"]) == 1 and v["hardware"][0]["board"] == "esp32dev"


def test_unconfirmed_manual_check_fails_and_blocks_promote(tmp_path):
    manual = [{"text": t, "confirmed": False} for t in SPEC["manual"]]
    rep = hwcheck.finish(SPEC, GOOD, "weather", "esp32dev", tmp_path, None, manual, 25)
    assert not rep["passed"] and "- [ ] The LED blinks" in (tmp_path / "TEST_REPORT.md").read_text()
    with pytest.raises(SystemExit, match="did not pass"):
        hwcheck.promote(tmp_path / "report.json", tmp_path, True)


def _simora_report(tmp_path, name="r.json", **kw):
    rep = {"simora": "0.0.1", "format": 1, "scenario": "spikes/bme280/scenario.yaml", "result": "pass",
           "engine": "Renode, version 1.15.3", "board": "blackpill-bme280", "models": {"bme280": "1"},
           "steps": [{"n": 1, "step": "uart", "result": "pass"}], "time_virtual_s": 1, "time_wall_s": 1}
    rep.update(kw)
    f = tmp_path / name
    f.write_text(json.dumps(rep))
    return f


def _repo(tmp_path, level="build"):
    repo = tmp_path / "drivers"
    for d in ("bme280", "ssd1306"):
        (repo / "drivers" / d).mkdir(parents=True)
        (repo / "drivers" / d / "library.json").write_text(json.dumps({"name": d, "verino": {"level": level}}))
    return repo


def test_sim_promotes_from_simora_report(tmp_path):
    repo, proj = _repo(tmp_path), Path(__file__).resolve().parents[1] / "examples" / "weather"
    r = _simora_report(tmp_path)
    assert hwcheck.promote_sim(proj, [r], repo, ["bme280"]) == ["bme280"]
    hwcheck.promote_sim(proj, [_simora_report(tmp_path, "r2.json", models={"bme280": "2"})], repo, ["bme280"])
    v = json.loads((repo / "drivers" / "bme280" / "library.json").read_text())["verino"]
    assert v["level"] == "sim" and len(v["sim"]) == 1 and v["sim"][0]["engine"] == "Renode"
    assert v["sim"][0]["models"] == {"bme280": "2"}   # the newer run of the same scenario replaces the record
    assert json.loads((repo / "drivers" / "ssd1306" / "library.json").read_text())["verino"]["level"] == "build"
    for only in ([], ["lis3dh"]):
        with pytest.raises(SystemExit, match="--driver"):
            hwcheck.promote_sim(proj, [r], repo, only)


def test_sim_never_lowers_hardware_and_refuses_failures(tmp_path):
    proj = Path(__file__).resolve().parents[1] / "examples" / "weather"
    repo = _repo(tmp_path, "hardware")
    hwcheck.promote_sim(proj, [_simora_report(tmp_path)], repo, ["bme280"])
    assert json.loads((repo / "drivers" / "bme280" / "library.json").read_text())["verino"]["level"] == "hardware"
    for i, kw in enumerate(({"result": "fail"}, {"engine": None}, {"format": 2},
                            {"steps": [{"n": 1, "step": "uart", "result": "fail"}]})):
        with pytest.raises(SystemExit):
            hwcheck.promote_sim(proj, [_simora_report(tmp_path, **kw)], _repo(tmp_path / f"x{i}"), ["bme280"])
