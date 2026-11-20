"""tools/pinpicker.py: the page's data, the check (pins.py rules), saving into verino.yaml, the HTTP API."""
import json
import sys
import threading
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pinpicker  # noqa: E402

BRIEF = """project: demo   # a comment that must survive
board: esp32dev
wifi: true
devices:
  - {name: env, driver: bme280, bus: i2c, address: 0x76}
pins:
  - {name: sda, role: i2c_sda}
  - {name: scl, role: i2c_scl}
  - {name: led, role: output}   # status LED
  - {name: pot, role: adc}
"""


def brief(tmp_path):
    p = tmp_path / "verino.yaml"
    p.write_text(BRIEF)
    return p


def test_state_colours_and_solves(tmp_path):
    st = pinpicker.state(brief(tmp_path))
    assert st["board"] == "esp32dev" and "esp32-s3-devkitc-1" in st["boards"]
    g = {x["gpio"]: x for x in st["gpios"]}
    assert g[34]["input_only"] and g[34]["adc"] == [1]
    assert g[0]["strapping"] and g[4]["adc_wifi"] == [2]   # ADC2 with Wi-Fi on
    assert g[25]["dac"]
    assert any(x["reserved"] for x in st["gpios"])          # flash pins of the module
    assert st["result"]["ok"] and {p["name"] for p in st["result"]["pins"]} == {"sda", "scl", "led", "pot"}
    pot = next(p for p in st["result"]["pins"] if p["name"] == "pot")
    assert pot["function"].startswith("ADC1")               # Wi-Fi on: the solver keeps to ADC1


def test_check_uses_the_solver_rules(tmp_path):
    b = pinpicker.yaml.safe_load(brief(tmp_path).read_text())
    ok = pinpicker.check(b, "esp32dev", {"led": 2})
    assert ok["ok"] and next(p for p in ok["pins"] if p["name"] == "led")["gpio"] == 2
    bad = pinpicker.check(b, "esp32dev", {"led": 34})       # input-only pin
    assert not bad["ok"] and "locked to GPIO34" in bad["error"]
    wifi = pinpicker.check(b, "esp32dev", {"pot": 4})       # ADC2 while Wi-Fi is on
    assert not wifi["ok"]


def test_save_edits_flow_entries_in_place(tmp_path):
    p = brief(tmp_path)
    out = pinpicker.save(p, "esp32dev", {"led": 2, "pot": 36})
    assert out["ok"]
    text = p.read_text()
    assert "# a comment that must survive" in text and "# status LED" in text
    assert "- {name: led, role: output, gpio: 2}   # status LED" in text
    assert "- {name: pot, role: adc, gpio: 36}" in text and "- {name: sda, role: i2c_sda}" in text
    out = pinpicker.save(p, "esp32dev", {"pot": 39})        # unlocking removes the gpio: again
    assert "- {name: led, role: output}   # status LED" in p.read_text() and "gpio: 39" in p.read_text()
    assert not pinpicker.save(p, "esp32dev", {"led": 34})["ok"] and "gpio: 39" in p.read_text()   # refused: unchanged


def test_save_can_change_the_board(tmp_path):
    p = brief(tmp_path)
    assert pinpicker.save(p, "esp32-s3-devkitc-1", {})["ok"]
    assert "board: esp32-s3-devkitc-1" in p.read_text()


def test_http_round_trip(tmp_path):
    p = brief(tmp_path)
    srv = pinpicker.serve(p, port=0, open_browser=False)
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    base = f"http://127.0.0.1:{srv.server_address[1]}"
    page = urllib.request.urlopen(base + "/").read().decode()
    assert "Verino pinpicker" in page and "/api/check" in page
    st = json.load(urllib.request.urlopen(base + "/api/state"))
    assert st["result"]["ok"]
    st2 = json.load(urllib.request.urlopen(base + "/api/state?board=esp32-s3-devkitc-1"))
    assert st2["board"] == "esp32-s3-devkitc-1" and st2["chip"] == "esp32s3"

    def post(path, body):
        req = urllib.request.Request(base + path, data=json.dumps(body).encode(), method="POST")
        return json.load(urllib.request.urlopen(req))
    assert not post("/api/check", {"board": "esp32dev", "locks": {"led": 34}})["ok"]
    try:
        post("/api/check", {"board": "nope", "locks": {}})
        raise AssertionError("an unknown board must be refused")
    except urllib.error.HTTPError as e:
        assert e.code == 400
    assert post("/api/save", {"board": "esp32dev", "locks": {"led": 2}})["ok"]
    t.join(timeout=5)                                       # a successful save stops the server
    assert not t.is_alive() and "gpio: 2" in p.read_text()
