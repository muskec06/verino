#!/usr/bin/env python3
"""Generate the STM32 pin alternate-function table of the stand-alone backend.

Source: embassy-rs/stm32-data-generated (data/chips/<CHIP>.json, Apache-2.0 or MIT, derived
from ST's CubeMX database). The network is not used here; download the chip files first:

  REV=<commit>; for c in STM32F411CE STM32F411RE; do
    curl -sSfLO https://raw.githubusercontent.com/embassy-rs/stm32-data-generated/$REV/data/chips/$c.json; done
  python tools/update_stm32_af.py --rev $REV --family f411 STM32F411CE.json STM32F411RE.json

Writes src/backends/stm32_af_<family>.h (the union of the given packages) and records the
revision in chipdata/stm32/UPSTREAM_COMMIT.
"""
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
KINDS = {"I2C": 1, "SPI": 2, "USART": 3, "ADC": 4, "TIM": 5, "CAN": 6}
SIGNALS = {  # (kind, signal) -> slot in the bus descriptor
    ("I2C", "SDA"): 0, ("I2C", "SCL"): 1,
    ("SPI", "SCK"): 0, ("SPI", "MOSI"): 1, ("SPI", "MISO"): 2,
    ("USART", "TX"): 0, ("USART", "RX"): 1,
    ("CAN", "TX"): 0, ("CAN", "RX"): 1,
}


# STM32F1 has no alternate-function numbers: AFIO_MAPR moves a peripheral's pins as a group (RM0008 9.3).
# peripheral -> (MAPR bit, field width, {remap value: pins it puts the peripheral on}). On F1 the table's
# `af` column is then a mask of the remap values under which the pin carries the signal (bit v = value v).
REMAP_F1 = {
    "SPI1": (0, 1, {0: "PA5 PA6 PA7", 1: "PB3 PB4 PB5"}),
    "I2C1": (1, 1, {0: "PB6 PB7", 1: "PB8 PB9"}),
    "USART1": (2, 1, {0: "PA9 PA10", 1: "PB6 PB7"}),
    "USART2": (3, 1, {0: "PA2 PA3", 1: "PD5 PD6"}),
    "USART3": (4, 2, {0: "PB10 PB11", 1: "PC10 PC11", 3: "PD8 PD9"}),
    "TIM1": (6, 2, {0: "PA8 PA9 PA10 PA11", 3: "PE9 PE11 PE13 PE14"}),
    "TIM2": (8, 2, {0: "PA0 PA1 PA2 PA3", 1: "PA15 PB3 PA2 PA3", 2: "PA0 PA1 PB10 PB11", 3: "PA15 PB3 PB10 PB11"}),
    "TIM3": (10, 2, {0: "PA6 PA7 PB0 PB1", 2: "PB4 PB5 PB0 PB1", 3: "PC6 PC7 PC8 PC9"}),
    "TIM4": (12, 1, {0: "PB6 PB7 PB8 PB9", 1: "PD12 PD13 PD14 PD15"}),
    "CAN1": (13, 2, {0: "PA11 PA12", 2: "PB8 PB9", 3: "PD0 PD1"}),
}


def f1_mask(periph: str, pin: str) -> int:
    """Remap values (bit mask) under which pin belongs to periph on STM32F1; 1 (no remap) when not listed."""
    if periph not in REMAP_F1:
        return 1
    return sum(1 << v for v, pins in REMAP_F1[periph][2].items() if pin in pins.split())


def pin_id(name: str) -> int:
    m = re.fullmatch(r"P([A-K])(\d+)", name)
    if not m:
        raise ValueError(name)
    return (ord(m.group(1)) - ord("A")) * 16 + int(m.group(2))


def rows(chip: dict) -> set[tuple]:
    out = set()
    f1 = chip["family"].startswith("STM32F1")
    for p in chip["cores"][0]["peripherals"]:
        name = "CAN1" if p["name"] == "CAN" else re.sub("^FDCAN", "CAN", re.sub("^UART", "USART", p["name"]))   # F1 parts with one bxCAN call it CAN; G4: FDCANn
        m = re.fullmatch(r"(I2C|SPI|USART|ADC|TIM|CAN)(\d+)", name)
        if not m:
            continue
        kind, num = m.group(1), int(m.group(2))
        if f1:   # no AF numbers: the remap mask stands in the af column
            for x in p.get("pins", []):
                x["af"] = f1_mask(name, x["pin"])
                if x["af"] == 0:
                    del x["af"]
        if kind == "ADC":   # analog inputs: slot = channel (INn), no alternate function
            for x in p.get("pins", []):
                ch = re.fullmatch(r"INP?(\d+)", x["signal"])   # H7: INPn
                if ch and not x["pin"].endswith("_C"):   # H7: a pad of its own beside the pin
                    out.add((KINDS[kind], num, int(ch.group(1)), pin_id(x["pin"]), 0, x["pin"]))
            continue
        if kind == "TIM":   # PWM outputs: slot = channel 1..4 (complementary CHxN outputs left out)
            for x in p.get("pins", []):
                ch = re.fullmatch(r"CH([1-4])", x["signal"])
                if ch and "af" in x:
                    out.add((KINDS[kind], num, int(ch.group(1)), pin_id(x["pin"]), x["af"], x["pin"]))
            continue
        for x in p.get("pins", []):
            slot = SIGNALS.get((kind, x["signal"]))
            if slot is not None and "af" in x:
                out.add((KINDS[kind], num, slot, pin_id(x["pin"]), x["af"], x["pin"]))
    return out


def timer_buses(chip: dict) -> dict:
    """TIMn -> 1 (APB1) or 2 (APB2): the bus whose clock the timer kernel uses."""
    out = {}
    for p in chip["cores"][0]["peripherals"]:
        m = re.fullmatch(r"TIM(\d+)", p["name"])
        rcc = p.get("rcc", {})
        clk = rcc.get("kernel_clock")
        if not isinstance(clk, str):   # a selectable kernel clock (G0 TIM1: CCIPR.TIM1SEL): its bus
            clk = rcc.get("bus_clock", "")
        if m and re.fullmatch(r"PCLK[12](_TIM)?", clk):
            out[int(m.group(1))] = int(clk[4])
    return out


def dma_routes(chip: dict) -> set[tuple]:
    """(kind, num, dir, dma, stream, request): DMA streams or channels a peripheral can use. F4: stream
    0..7 and its channel select; L4: channel 1..7 and its CSELR value; F1: channel 1..7, request 0 (fixed
    mapping); G0 (DMAMUX): channel 0 = any channel of DMA1, request = the DMAMUX request id.
    dir 0 = RX (peripheral to memory), 1 = TX."""
    out = set()
    for p in chip["cores"][0]["peripherals"]:
        m = re.fullmatch(r"(I2C|SPI|USART|ADC)(\d+)", re.sub("^UART", "USART", p["name"]))
        if not m:
            continue
        for x in p.get("dma_channels", []):
            ch = re.fullmatch(r"DMA(\d)_CH(\d)", x.get("channel", ""))
            sig = {"RX": 0, "TX": 1}.get(x["signal"], 0 if m.group(1) == "ADC" else None)
            if sig is None:
                continue
            if ch:
                out.add((KINDS[m.group(1)], int(m.group(2)), sig, int(ch.group(1)), int(ch.group(2)), x.get("request", 0)))
            elif x.get("dmamux") == "DMAMUX1" and "request" in x:
                out.add((KINDS[m.group(1)], int(m.group(2)), sig, 1, 0, x["request"]))
    return out


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("chips", nargs="+", type=Path)
    ap.add_argument("--family", required=True)
    ap.add_argument("--rev", required=True)
    a = ap.parse_args()
    table, names, buses, dma = set(), [], {}, set()
    for f in a.chips:
        chip = json.loads(f.read_text())
        names.append(chip["name"])
        table |= rows(chip)
        buses.update(timer_buses(chip))
        dma |= dma_routes(chip)
    kind_name = {v: k for k, v in KINDS.items()}
    fams = {json.loads(f.read_text())["family"][:7] for f in a.chips}
    f1 = "STM32F1" in fams
    family_kind = "stream" if fams & {"STM32F4", "STM32F2", "STM32F7"} else "cselr" if "STM32L4" in fams else "channel"
    lines = [
        f"// Generated by tools/update_stm32_af.py from embassy-rs/stm32-data-generated {a.rev[:12]}",
        f"// ({', '.join(names)}; Apache-2.0 or MIT, derived from ST CubeMX data). Do not edit.",
        "#pragma once",
        "#include <stdint.h>",
        "namespace verino::stm32 {",
        "// kind: 1 I2C, 2 SPI, 3 USART, 4 ADC, 5 TIM, 6 CAN; slot: I2C 0 SDA 1 SCL, SPI 0 SCK 1 MOSI 2 MISO, USART and CAN",
        "// 0 TX 1 RX,",
        "// ADC: the input channel (INn; af unused: the pin is set to analog mode); TIM: the channel 1..4",
        "// Separate tables, so a program links only the ones it uses (buses: every program with a bus;",
        "// ADC inputs: AnalogIn; timer channels: Pwm, Counter, Encoder; CAN pins: vr::Can). An empty table holds",
        "// one row of kind 0.",
        "struct Af { uint8_t kind, num, slot, pin, af; };",
    ]
    for name, kinds in (("kAf", (1, 2, 3)), ("kAdcIn", (4,)), ("kTimCh", (5,)), ("kCan", (6,))):
        lines.append(f"constexpr Af {name}[] = {{")
        if not any(t[0] in kinds for t in table):
            lines.append("    {0, 0, 0, 0xFF, 0},     // none on this chip")
        for k, n, slot, pin, af, pname in sorted(t for t in table if t[0] in kinds):
            alt = f"remap {af:#06b}" if f1 else f"AF{af}"
            note = f"IN{slot}" if kind_name[k] == "ADC" else f"CH{slot} {alt}" if kind_name[k] == "TIM" else alt
            lines.append(f"    {{{k}, {n}, {slot}, {pin}, {af}}},".ljust(26) + f"// {kind_name[k]}{n} {pname} {note}")
        lines.append("};")
    lines += ["// Timer -> APB bus of its clock (1 or 2); the timer clock is twice PCLK when that APB is divided.",
              "struct TimBus { uint8_t num, apb; };", "constexpr TimBus kTimBus[] = {"]
    lines += [f"    {{{n}, {b}}}," for n, b in sorted(buses.items())]
    lines += ["};",
              "// DMA routes: kind as above, dir 0 RX (peripheral to memory) / 1 TX, controller, stream (F4, 0..7) or",
              "// channel (1..7; 0: any channel, DMAMUX) and the request (F4 channel select, L4 CSELR, G0 DMAMUX id; F1: 0).",
              "// One table per peripheral kind, so a program links only the routes it uses.",
              "struct DmaRoute { uint8_t kind, num, dir, dma, stream, request; };"]
    for name, kind in (("kDmaI2c", 1), ("kDmaSpi", 2), ("kDmaUart", 3), ("kDmaAdc", 4)):
        lines.append(f"constexpr DmaRoute {name}[] = {{")
        if not any(x[0] == kind for x in dma):
            lines.append("    {0, 0, 0, 0, 0, 0},     // none on this chip")
        for k, n, d, ctl, st, req in sorted(x for x in dma if x[0] == kind):
            where = (f"stream {st} channel {req}" if family_kind == "stream" else
                     f"any channel, DMAMUX request {req}" if st == 0 else
                     f"channel {st}" + (f" request {req}" if family_kind == "cselr" else ""))
            lines.append(f"    {{{k}, {n}, {d}, {ctl}, {st}, {req}}},".ljust(26) + f"// {kind_name[k]}{n} {'TX' if d else 'RX'} DMA{ctl} {where}")
        lines.append("};")
    if f1:
        lines += ["// STM32F1: AFIO_MAPR field of each remappable peripheral (kind and num as above, bit, width). For these",
                  "// the af column of the tables above is the mask of remap values that put the pin on the peripheral.",
                  "struct Remap { uint8_t kind, num, shift, width; };", "constexpr Remap kRemap[] = {"]
        for periph, (shift, width, _) in REMAP_F1.items():
            k, n = re.fullmatch(r"(I2C|SPI|USART|TIM|CAN)(\d+)", periph).groups()
            lines.append(f"    {{{KINDS[k]}, {n}, {shift}, {width}}},".ljust(26) + f"// {periph}")
        lines.append("};")
    lines += ["}  // namespace verino::stm32", ""]
    out = ROOT / "src" / "backends" / f"stm32_af_{a.family}.h"
    out.write_text("\n".join(lines))
    meta = ROOT / "chipdata" / "stm32"
    meta.mkdir(parents=True, exist_ok=True)
    (meta / "UPSTREAM_COMMIT").write_text(f"embassy-rs/stm32-data-generated {a.rev}\n")
    print(f"wrote {out.relative_to(ROOT)}: {len(table)} entries from {', '.join(names)}")


if __name__ == "__main__":
    main()
