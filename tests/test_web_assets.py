"""tools/web_assets.py: web/ files become gzip bytes in include/web_assets.h, reproducibly."""
import gzip
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import web_assets  # noqa: E402


def arrays(text: str) -> dict:
    out = {}
    for name, body in re.findall(r"constexpr uint8_t (\w+)\[\] = \{(.*?)\};", text, re.S):
        out[name] = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", body))
    return out


def test_files_round_trip_and_get_their_type(tmp_path):
    (tmp_path / "web" / "css").mkdir(parents=True)
    page = "<!doctype html><title>t</title>" + "<p>same line again</p>" * 40
    (tmp_path / "web" / "index.html").write_text(page)
    (tmp_path / "web" / "css" / "app.css").write_text("body{margin:0}")
    assert web_assets.main([str(tmp_path)]) == 0
    text = (tmp_path / "include" / "web_assets.h").read_text()
    got = arrays(text)
    assert gzip.decompress(got["index_html"]).decode() == page
    assert gzip.decompress(got["css_app_css"]).decode() == "body{margin:0}"
    assert len(got["index_html"]) < len(page) / 3   # repetitive HTML compresses well
    assert 'index_html_type[] = "text/html; charset=utf-8"' in text and 'css_app_css_type[] = "text/css"' in text


def test_output_is_reproducible_and_check_sees_changes(tmp_path):
    (tmp_path / "web").mkdir()
    f = tmp_path / "web" / "index.html"
    f.write_text("<p>a</p>")
    web_assets.main([str(tmp_path)])
    first = (tmp_path / "include" / "web_assets.h").read_bytes()
    web_assets.main([str(tmp_path)])
    assert (tmp_path / "include" / "web_assets.h").read_bytes() == first   # gzip time 0, no name
    assert web_assets.main([str(tmp_path), "--check"]) == 0
    f.write_text("<p>b</p>")
    assert web_assets.main([str(tmp_path), "--check"]) == 1   # twin: a changed file is caught


def test_a_file_too_large_to_embed_is_refused(tmp_path):
    (tmp_path / "web").mkdir()
    (tmp_path / "web" / "big.bin").write_bytes(bytes(web_assets.MAX_BYTES + 1))
    try:
        web_assets.main([str(tmp_path)])
    except ValueError as ex:
        assert "filesystem" in str(ex)
    else:
        raise AssertionError("an oversized asset was embedded")


def test_another_zlib_gives_the_same_content(tmp_path, monkeypatch):
    (tmp_path / "web").mkdir()
    (tmp_path / "web" / "a.html").write_text("<p>hello hello hello</p>" * 20)
    assert web_assets.main([str(tmp_path)]) == 0
    dest = tmp_path / "include" / "web_assets.h"
    before = dest.read_text()
    monkeypatch.setattr(web_assets, "compress", lambda d: gzip.compress(d, compresslevel=1, mtime=0))
    assert web_assets.header(tmp_path / "web") != before
    assert web_assets.main([str(tmp_path), "--check"]) == 0 and web_assets.main([str(tmp_path)]) == 0
    assert dest.read_text() == before
    dest.write_text(before.replace("0x1f, 0x8b", "0x1f, 0x8c", 1))   # twin: damaged bytes are caught
    assert web_assets.main([str(tmp_path), "--check"]) == 1


def test_web_dashboard_header_is_current():
    assert web_assets.main([str(ROOT / "examples" / "web_dashboard"), "--check"]) == 0
