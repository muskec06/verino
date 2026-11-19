#!/usr/bin/env python3
"""Generate the per-chip capability tables in chipdata/caps/ (never edit them by hand).

    python tools/update_caps.py --idf <esp-idf> [--stm32 STM32F411CE.json ...] [--check]

Sources:
  ESP32 family  ESP-IDF components/soc/<chip>/include/soc/soc_caps.h (ADC, DAC, LEDC, UART, I2C, SPI,
                Wi-Fi), the HAL headers for the counts that left soc_caps.h in IDF 6
                (esp_hal_pcnt/<chip>/include/hal/pcnt_ll.h, esp_hal_timg/<chip>/include/hal/timg_ll.h),
                and chipdata/espressif/<chip>.yaml for the ADC2 / Wi-Fi conflict.
  STM32         embassy-rs/stm32-data-generated chip JSON: peripherals and their register blocks
                (timer width and channel count from the block: TIM_GP32, TIM_GP16, TIM_2CH, ...).

One JSON file per chip, same schema for both families, so tools ask the same questions:
  adc {units, channels: [per unit], wifi_conflict_units}, dac {channels}, pwm {channels, timers},
  counter {units}, timer {units}, uart / i2c / spi {count}, wifi, and for STM32 a timers list.
--check compares instead of writing (CI: the tables are up to date with their sources).
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "chipdata" / "caps"
SCHEMA = 1

# stm32-data timer register blocks -> (counter bits, capture/compare channels)
TIM_BLOCKS = {"TIM_GP32": (32, 4), "TIM_GP16": (16, 4), "TIM_ADV": (16, 4), "TIM_2CH": (16, 2),
              "TIM_1CH": (16, 1), "TIM_2CH_CMP": (16, 2), "TIM_1CH_CMP": (16, 1), "TIM_BASIC": (16, 0)}


def macros(path: Path) -> dict[str, str]:
    """#define NAME value and #define NAME(ARG) value, comments dropped."""
    out = {}
    if not path.is_file():
        return out
    for line in path.read_text().splitlines():
        m = re.match(r"\s*#define\s+(\w+)(\(\w+\))?\s+(.*?)\s*(//.*|/\*.*)?$", line)
        if m:
            out[m.group(1) + (m.group(2) or "")] = m.group(3)
    return out


def c_int(expr: str, **args: int) -> int:
    """Evaluate the small C expressions soc_caps.h uses: (2U), ((N==0)? 8: 10)."""
    e = expr
    for k, v in args.items():
        e = re.sub(rf"\b{k}\b", str(v), e)
    e = re.sub(r"\b(\d+)[uU][lL]?\b", r"\1", e)
    while "?" in e:
        e2 = re.sub(r"\(?\s*([^()?:]+?)\s*\)?\s*\?\s*([^?:()]+?)\s*:\s*([^?:()]+?)(?=\s*\)|$)", r"(\2 if \1 else \3)", e, count=1)
        if e2 == e:
            raise ValueError(f"cannot read {expr!r}")
        e = e2
    if not re.fullmatch(r"[\d\s()=!<>a-z]+", e):
        raise ValueError(f"cannot read {expr!r}")
    return int(eval(e, {"__builtins__": {}}))   # digits, comparisons and 'if'/'else' only


def get(m: dict[str, str], name: str, default: int = 0, **args: int) -> int:
    for k, v in m.items():
        if k == name or k.startswith(name + "("):
            arg = re.match(r"\w+\((\w+)\)", k)
            return c_int(v, **({arg.group(1): args["unit"]} if arg else {}))
    return default


def esp_caps(idf: Path, chip: str) -> dict:
    comp = idf / "components"
    soc = macros(comp / "soc" / chip / "include" / "soc" / "soc_caps.h")
    if not soc:
        raise SystemExit(f"update_caps: no soc_caps.h for {chip} under {idf}")
    pcnt = macros(comp / "esp_hal_pcnt" / chip / "include" / "hal" / "pcnt_ll.h")
    timg = macros(comp / "esp_hal_timg" / chip / "include" / "hal" / "timg_ll.h")
    gpio_yaml = yaml.safe_load((ROOT / "chipdata" / "espressif" / f"{chip}.yaml").read_text())
    adc_y = gpio_yaml.get("peripheral", {}).get("ADC", {})
    units = get(soc, "SOC_ADC_PERIPH_NUM")
    has_pcnt = get(soc, "SOC_PCNT_SUPPORTED") == 1
    return {
        "schema": SCHEMA,
        "chip": chip,
        "family": "esp32",
        "adc": {"units": units, "channels": [get(soc, "SOC_ADC_CHANNEL_NUM", unit=u) for u in range(units)],
                "bits": 12, "wifi_conflict_units": [2] if adc_y.get("wifi_conflict") and units > 1 else []},
        "dac": {"channels": get(soc, "SOC_DAC_CHAN_NUM") if get(soc, "SOC_DAC_SUPPORTED") else 0},
        "pwm": {"channels": get(soc, "SOC_LEDC_CHANNEL_NUM"), "timers": get(soc, "SOC_LEDC_TIMER_NUM"),
                "max_bits": min(14, get(soc, "SOC_LEDC_TIMER_BIT_WIDTH")), "any_pin": True},
        "counter": {"units": get(pcnt, "PCNT_LL_INST_NUM") * get(pcnt, "PCNT_LL_UNITS_PER_INST") if has_pcnt else 0},
        "timer": {"units": get(timg, "TIMG_LL_INST_NUM") * get(timg, "TIMG_LL_GPTIMERS_PER_INST")},
        "uart": {"count": get(soc, "SOC_UART_HP_NUM", get(soc, "SOC_UART_NUM"))},
        "i2c": {"count": get(soc, "SOC_HP_I2C_NUM", get(soc, "SOC_I2C_NUM"))},
        "spi": {"count": get(soc, "SOC_SPI_PERIPH_NUM") - 1},   # SPI1 runs the flash
        "wifi": get(soc, "SOC_WIFI_SUPPORTED") == 1,
    }


def stm32_caps(path: Path) -> dict:
    chip = json.loads(path.read_text())
    periph = chip["cores"][0]["peripherals"]
    names = {p["name"] for p in periph}
    timers = []
    for p in periph:
        m = re.fullmatch(r"TIM(\d+)", p["name"])
        block = p.get("registers", {}).get("block", "")
        if m and block in TIM_BLOCKS:
            bits, ch = TIM_BLOCKS[block]
            timers.append({"num": int(m.group(1)), "bits": bits, "channels": ch, "block": block})
    timers.sort(key=lambda t: t["num"])
    adcs = sorted(int(n[3:]) for n in names if re.fullmatch(r"ADC\d", n))
    channels = []
    for u in adcs:
        p = next(x for x in periph if x["name"] == f"ADC{u}")
        channels.append(len({x["signal"] for x in p.get("pins", []) if re.fullmatch(r"IN\d+", x["signal"])}))
    dac = next((x for x in periph if re.fullmatch(r"DAC\d?", x["name"])), None)
    count = lambda rx: len([n for n in names if re.fullmatch(rx, n)])   # noqa: E731
    return {
        "schema": SCHEMA,
        "chip": chip["name"],
        "family": "stm32",
        "adc": {"units": len(adcs), "channels": channels, "bits": 12, "wifi_conflict_units": []},
        "dac": {"channels": len({x["signal"] for x in dac.get("pins", []) if x["signal"].startswith("OUT")}) if dac else 0},
        "pwm": {"channels": sum(t["channels"] for t in timers), "timers": len([t for t in timers if t["channels"]]),
                "max_bits": 16, "any_pin": False},
        "counter": {"units": len([t for t in timers if t["channels"] >= 2])},   # slave mode (external clock): not TIM10/11
        "timer": {"units": len(timers)},
        "uart": {"count": count(r"U(S)?ART\d+")},
        "i2c": {"count": count(r"I2C\d+")},
        "spi": {"count": count(r"SPI\d+")},
        "wifi": False,
        "timers": timers,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="update_caps.py")
    ap.add_argument("--idf", type=Path, help="ESP-IDF root (the one PlatformIO uses: ~/.platformio/packages/framework-espidf)")
    ap.add_argument("--stm32", type=Path, nargs="*", default=[], help="stm32-data-generated chip JSON files")
    ap.add_argument("--check", action="store_true", help="compare with chipdata/caps instead of writing")
    a = ap.parse_args(argv)
    tables = []
    if a.idf:
        for f in sorted((ROOT / "chipdata" / "espressif").glob("esp32*.yaml")):
            tables.append(esp_caps(a.idf, f.stem))
    tables += [stm32_caps(p) for p in a.stm32]
    if not tables:
        ap.error("give --idf and/or --stm32")
    stale = 0
    OUT.mkdir(parents=True, exist_ok=True)
    for t in tables:
        out = OUT / f"{t['chip'].lower()}.json"
        text = json.dumps(t, indent=2, sort_keys=True) + "\n"
        if a.check:
            if not out.is_file() or out.read_text() != text:
                print(f"stale: {out.relative_to(ROOT)}")
                stale += 1
        else:
            out.write_text(text)
            print(f"wrote {out.relative_to(ROOT)}")
    return 1 if stale else 0


if __name__ == "__main__":
    sys.exit(main())
