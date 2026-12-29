#!/usr/bin/env python3
"""Verino CubeMX mode: read a STM32CubeMX .ioc file and generate what the CubeMX-mode backend needs.

  python tools/ioc.py gen  PROJECT.ioc [--log-uart N] [--no-patch]
  python tools/ioc.py init PROJECT.ioc --board BOARD [--log-uart N]   (gen + platformio.ini + tools/verino_pre.py)
  python tools/ioc.py show PROJECT.ioc [--json]

gen writes, next to the CubeMX sources (ProjectManager.MainLocation, e.g. Core/Src and Core/Inc):
  Inc/pins.h        GPIO labels -> vr::PinId, peripherals -> vr::I2cBus / SpiBus / UartBus
  Inc/verino_ioc.h  table sizes, which UART RX / EXTI lines Verino may use, HAL tick source
  Src/verino_ioc.c  handle tables indexed by peripheral number (vr_ioc_i2c[1] = &hi2c1)
and inserts two lines into main.c (a prototype in USER CODE PFP, the call in USER CODE 2).
Everything is regenerated from the .ioc, so re-run after every CubeMX change; it never touches
code outside USER CODE blocks. The contract is documented in src/backends/stm32cube_ioc.cpp.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PIN_RE = re.compile(r"^P([A-K])(\d{1,2})(?![0-9])")
PERIPH_RE = re.compile(r"^(I2C|SPI|USART|UART)(\d+)_(SDA|SCL|SCK|MOSI|MISO|TX|RX)$")
TIM_RE = re.compile(r"^(?:S_)?TIM(\d+)_CH(\d)$")   # S_TIM2_CH3: a timer channel pin
APB2_TIMERS = {1, 8, 9, 10, 11, 15, 16, 17, 20}    # on APB2 where a part has two APBs (F, L, G4, H, WB)
ADC_RE = re.compile(r"^ADC(\d*|x)_IN(\d+)$")   # ADC1_IN5; ADC_IN5 (L1); ADCx_IN5 (F1/F4: any ADC)
CMSIS_NAMES = re.compile(r"^(GPIO[A-K]|I2C\d|SPI\d|U?S?ART\d|TIM\d+|ADC\d?|DMA\d|EXTI|RCC|PWR|FLASH|RTC|IWDG|WWDG|CRC|DAC\d?|CAN\d?|USB|SYSCFG|NVIC|SCB|DWT|SysTick)$")
CALL = "vr_app_main();  /* Verino: runs the application, does not return (tools/ioc.py) */"
PROTO = "void vr_app_main(void);  /* Verino (tools/ioc.py) */"


@dataclass
class Pin:
    name: str        # PA5
    pid: int         # port * 16 + pin
    signal: str
    label: str = ""
    key: str = ""    # name as written in the .ioc, e.g. PA0-WKUP


@dataclass
class Bus:
    kind: str        # I2C, SPI, UART
    num: int
    pins: dict = field(default_factory=dict)  # role -> Pin
    irq: bool = False
    dma_rx: bool = False

    @property
    def handle(self) -> str:
        return {"I2C": "hi2c", "SPI": "hspi", "UART": "huart"}[self.kind] + str(self.num)


@dataclass
class Adc:
    num: int                                       # 1 for "ADC" on single-ADC parts
    peripheral: str                                # ADC1, or ADC when the part has one
    pins: list = field(default_factory=list)       # (Pin, channel)
    owner: str = ""                                # why user code owns it (continuous, scan, DMA); "" = free

    @property
    def handle(self) -> str:
        return "hadc" if self.peripheral == "ADC" else f"hadc{self.num}"


@dataclass
class Tim:
    num: int
    clock: int = 0                                 # timer input clock from the .ioc's RCC values, 0 = unknown
    pwm: list = field(default_factory=list)        # (Pin, channel) set to PWM generation
    encoder: list = field(default_factory=list)    # (Pin, channel) of the encoder interface (CH1, CH2)

    @property
    def handle(self) -> str:
        return f"htim{self.num}"


@dataclass
class Ioc:
    path: Path
    props: dict
    pins: list
    buses: dict      # (kind, num) -> Bus
    exti_irq: set    # EXTI lines whose NVIC vector is enabled
    warnings: list
    freertos: bool = False
    default_task: tuple = ("StartDefaultTask", 0)   # (entry function, stack in words; 0 = unknown)
    adcs: dict = field(default_factory=dict)         # num -> Adc
    tims: dict = field(default_factory=dict)         # num -> Tim (PWM or encoder channels only)

    def get(self, key, default=""):
        return self.props.get(key, default)

    @property
    def family(self) -> str:
        return self.get("Mcu.Family")

    @property
    def timebase_systick(self) -> bool:
        tb = self.get("NVIC.TimeBase", "SysTick_IRQn")
        return tb in ("", "SysTick_IRQn")


def parse_props(text: str) -> dict:
    props = {}
    for line in text.splitlines():
        if not line or line.startswith("#") or "=" not in line:
            continue
        k, v = line.split("=", 1)
        props[k.strip()] = v.strip().replace("\\:", ":").replace("\\#", "#")
    return props


def exti_lines(irq_name: str) -> list[int]:
    """EXTI0_IRQn -> [0]; EXTI9_5_IRQn -> 5..9; EXTI4_15_IRQn (G0) -> 4..15."""
    m = re.fullmatch(r"EXTI(\d+)(?:_(\d+))?_IRQn", irq_name)
    if not m:
        return []
    a, b = int(m.group(1)), int(m.group(2) or m.group(1))
    lo, hi = min(a, b), max(a, b)
    return list(range(lo, hi + 1))


def parse(path: Path) -> Ioc:
    props = parse_props(path.read_text(encoding="utf-8", errors="replace"))
    warnings = []
    pins = []
    for key, sig in props.items():
        if not key.endswith(".Signal"):
            continue
        pname = key[: -len(".Signal")]
        m = PIN_RE.match(pname)
        if not m:
            continue  # virtual pins (VP_...), RCC_OSC pins keep their names too but are not GPIO users
        pid = (ord(m.group(1)) - ord("A")) * 16 + int(m.group(2))
        pins.append(Pin(f"P{m.group(1)}{m.group(2)}", pid, sig, props.get(f"{pname}.GPIO_Label", ""), pname))
    pins.sort(key=lambda p: p.pid)

    nvic_on = {k[5:]: v.split(":")[0] == "true" for k, v in props.items() if k.startswith("NVIC.") and k.endswith("_IRQn")}
    exti_irq = {line for irq, on in nvic_on.items() if on for line in exti_lines(irq)}
    dma_rx = {v for k, v in props.items() if re.fullmatch(r"Dma\.Request\d+", k)}

    buses: dict = {}
    for p in pins:
        m = PERIPH_RE.match(p.signal)
        if not m:
            continue
        kind = "UART" if m.group(1) in ("USART", "UART") else m.group(1)
        num = int(m.group(2))
        bus = buses.setdefault((kind, num), Bus(kind, num))
        bus.pins[m.group(3)] = p
    for (kind, num), bus in buses.items():
        if kind == "UART":
            bus.irq = any(on and num in uart_irq_ports(irq) for irq, on in nvic_on.items())
            bus.dma_rx = f"USART{num}_RX" in dma_rx or f"UART{num}_RX" in dma_rx
    swd = [p.name for p in pins if p.name in ("PA13", "PA14") and p.signal.startswith(("GPIO_", "GPXTI"))]
    if swd:
        warnings.append(f"{' and '.join(swd)} used as GPIO: SWD debugging and flashing stop working once the "
                        "firmware runs (connect under reset to recover)")
    for key in props:
        m = re.match(r"^(LPUART\d+)_", props[key]) if key.endswith(".Signal") else None
        if m:
            warnings.append(f"{m.group(1)} is not supported by Verino (only USART/UART); left out")
            break
    freertos = any(re.fullmatch(r"Mcu\.IP\d+", k) and v == "FREERTOS" for k, v in props.items())
    task = ("StartDefaultTask", 0)
    if freertos:
        # FREERTOS.Tasks01=defaultTask,24,128,StartDefaultTask,Default,NULL,Dynamic,NULL,NULL
        # (name, priority, stack size in words, entry function, ...). The first task is the default one.
        fields = props.get("FREERTOS.Tasks01", "").split(",")
        if len(fields) >= 4 and fields[2].strip().isdigit():
            task = (fields[3].strip(), int(fields[2]))
        if task[1] and task[1] < 512:
            warnings.append(f"FreeRTOS: the Verino app runs in {task[0]} with a {task[1]}-word stack; vr::log and "
                            "drivers need more, set at least 512 words (CubeMX: FREERTOS > Tasks and Queues)")
    adcs: dict = {}
    ips = sorted(v for k, v in props.items() if re.fullmatch(r"Mcu\.IP\d+", k) and re.fullmatch(r"ADC\d*", v))
    for p in pins:
        m = ADC_RE.match(p.signal)
        if not m:
            continue
        ch = int(m.group(2))
        q = m.group(1)
        if q == "x":   # the ADC whose regular channel list has this channel, else the first ADC in use
            uses = [ip for ip in ips if any(re.fullmatch(rf"{ip}\.Channel-\d+#ChannelRegularConversion", k)
                                            and v == f"ADC_CHANNEL_{ch}" for k, v in props.items())]
            q = (uses or ips or ["ADC1"])[0][3:]
        num = int(q or 1)
        adc = adcs.setdefault(num, Adc(num, f"ADC{q}"))
        adc.pins.append((p, ch))
    for adc in adcs.values():
        q = adc.peripheral
        why = []
        def on(key):   # ENABLE, ADC_SCAN_ENABLE, ... (DISABLE values contain ENABLE too)
            v = props.get(f"{q}.{key}", "")
            return bool(re.search(r"(^|_)ENABLE$", v))
        if on("ContinuousConvMode"):
            why.append("continuous conversion")
        if on("ScanConvMode"):
            why.append("scan mode")
        n = props.get(f"{q}.NbrOfConversion", "1")
        if n.isdigit() and int(n) > 1:
            why.append(f"{n} regular conversions")
        if q in dma_rx or (q == "ADC" and "ADC1" in dma_rx):
            why.append("DMA")
        adc.owner = ", ".join(why)
    tims: dict = {}
    for p in pins:
        m = TIM_RE.match(p.signal)
        if not m:
            continue
        n, ch = int(m.group(1)), int(m.group(2))
        use = props.get(f"SH.{p.signal if p.signal.startswith('S_') else 'S_' + p.signal}.0", "")
        pwm = f"TIM{n}.Channel-PWM Generation{ch} CH{ch}" in props or "PWM Generation" in use
        enc = "Encoder_Interface" in use or (f"TIM{n}.EncoderMode" in props and ch in (1, 2))
        if not (pwm or enc):
            continue   # input capture, output compare, ...: user code
        t = tims.setdefault(n, Tim(n))
        (t.pwm if pwm else t.encoder).append((p, ch))
    two_apb = any(k.startswith("RCC.APB2TimFreq_Value") for k in props)
    for t in tims.values():
        key = ("RCC.APB2TimFreq_Value" if t.num in APB2_TIMERS else "RCC.APB1TimFreq_Value") if two_apb else "RCC.APBTimFreq_Value"
        v = props.get(key, "")
        t.clock = int(float(v)) if re.fullmatch(r"\d+(\.\d+)?", v) else 0
    return Ioc(path, props, pins, buses, exti_irq, warnings, freertos, task, adcs, tims)


def uart_irq_ports(irq_name: str) -> list[int]:
    """USART2_IRQn -> [2]; USART3_4_LPUART1_IRQn (G0, shared vector) -> [3, 4]."""
    m = re.fullmatch(r"U?S?ART(\d+(?:_\d+)*)(?:_LPUART\d+)?_IRQn", irq_name)
    return [int(x) for x in m.group(1).split("_")] if m else []


def ident(label: str) -> str:
    s = re.sub(r"\W", "_", label.strip())
    if not s:
        return ""
    if s[0].isdigit():
        s = "P_" + s
    return s


def col(code: str, comment: str) -> str:
    return f"{code:<51} // {comment}"


def pid_expr(p: Pin) -> str:
    return f"{ord(p.name[1]) - ord('A')} * 16 + {p.name[2:]}"


def uart_rx_ok(bus: Bus) -> bool:
    return "RX" in bus.pins and bus.irq and not bus.dma_rx


def render_pins_h(ioc: Ioc) -> tuple[str, list[str]]:
    warns = []
    out = [f"// Generated by tools/ioc.py from {ioc.path.name} ({ioc.get('Mcu.UserName')}). Do not edit:",
           "// change the .ioc in CubeMX and run tools/ioc.py gen again.",
           "#pragma once", "#include <verino.h>", "", "namespace pins {"]
    seen = {}
    for p in ioc.pins:
        adc = ADC_RE.match(p.signal)
        tim = next((t for t in ioc.tims.values() if any(q is p for q, _ in t.pwm + t.encoder)), None)
        if not p.label or not (p.signal.startswith("GPIO_") or p.signal.startswith("GPXTI") or adc or tim):
            continue
        name = ident(p.label)
        if CMSIS_NAMES.match(name):
            warns.append(f"label {p.label} on {p.name} is also a CMSIS macro name; renamed to {name}_PIN")
            name += "_PIN"
        if name in seen:
            warns.append(f"label {p.label} is used on {seen[name]} and {p.name}; the second one is left out")
            continue
        seen[name] = p.name
        kind = {"GPIO_Output": "output", "GPIO_Input": "input", "GPIO_Analog": "analog"}.get(p.signal, "")
        if adc:
            a = next(a for a in ioc.adcs.values() if any(q is p for q, _ in a.pins))
            kind = p.signal + (" (vr::AnalogIn)" if not a.owner else f"; {a.peripheral}: {a.owner} in user code, not for vr::AnalogIn")
        if tim:
            ch = next(c for q, c in tim.pwm + tim.encoder if q is p)
            kind = f"TIM{tim.num}_CH{ch} " + ("PWM (vr::Pwm)" if any(q is p for q, _ in tim.pwm) else "encoder (vr::Encoder)")
        if p.signal.startswith("GPXTI"):
            edge = ioc.get(f"{p.key}.GPIO_ModeDefaultEXTI", "")
            kind = "EXTI" + (" falling" if "FALLING" in edge else " rising" if "RISING" in edge else "")
            line = p.pid & 15
            if line not in ioc.exti_irq:
                warns.append(f"{p.label} ({p.name}) is an EXTI pin but its EXTI interrupt is off in NVIC; on_falling/on_rising will not fire")
        out.append(col(f"constexpr vr::PinId {name} = {pid_expr(p)};", f"{p.name} {kind}".rstrip()))
    by_kind: dict = {}
    for (kind, num), bus in sorted(ioc.buses.items()):
        by_kind.setdefault(kind, []).append(bus)
        role = {"I2C": ("SDA", "SCL"), "SPI": ("SCK", "MOSI", "MISO"), "UART": ("TX", "RX")}[kind]
        args = [str(num)] + [pid_expr(bus.pins[r]) if r in bus.pins else "vr::kNoPin" for r in role]
        typ = {"I2C": "I2cBus", "SPI": "SpiBus", "UART": "UartBus"}[kind]
        label = {"I2C": "I2C", "SPI": "SPI", "UART": "USART"}[kind]
        desc = ", ".join(f"{r}={bus.pins[r].name}" for r in role if r in bus.pins)
        note = ""
        if kind == "UART" and "RX" in bus.pins and not uart_rx_ok(bus):
            note = "; RX: " + ("DMA in user code, not for vr::Uart" if bus.dma_rx else "USART interrupt off in NVIC, not for vr::Uart")
        out.append(col(f"constexpr vr::{typ} {label}{num}_BUS{{{', '.join(args)}}};", f"{bus.handle}: {desc}{note}"))
    for kind, alias in (("I2C", "I2C_MAIN"), ("SPI", "SPI_MAIN")):
        if len(by_kind.get(kind, [])) == 1:
            b = by_kind[kind][0]
            typ = {"I2C": "I2cBus", "SPI": "SpiBus"}[kind]
            out.append(col(f"constexpr vr::{typ} {alias} = {kind}{b.num}_BUS;", "the only one in the .ioc"))
    out += ["}  // namespace pins", ""]
    return "\n".join(out), warns


def adc_max(ioc: Ioc) -> int:
    return max(ioc.adcs) + 1 if ioc.adcs else 1


def table_max(ioc: Ioc, kind: str) -> int:
    nums = [n for (k, n) in ioc.buses if k == kind]
    return max(nums) + 1 if nums else 1


def tim_max(ioc: Ioc) -> int:
    return max(ioc.tims) + 1 if ioc.tims else 1


def render_ioc_h(ioc: Ioc) -> str:
    rx_mask = sum(1 << b.num for (k, _), b in ioc.buses.items() if k == "UART" and uart_rx_ok(b))
    exti_mask = 0
    for p in ioc.pins:
        if p.signal.startswith("GPXTI") and (p.pid & 15) in ioc.exti_irq:
            exti_mask |= 1 << (p.pid & 15)
    tb = ioc.get("NVIC.TimeBase", "SysTick_IRQn") or "SysTick_IRQn"
    return "\n".join([
        f"// Generated by tools/ioc.py from {ioc.path.name}. Do not edit. Contract: src/backends/stm32cube_ioc.cpp",
        "#pragma once",
        '#include "main.h"',
        f"#define VR_IOC_I2C_MAX {table_max(ioc, 'I2C')}",
        f"#define VR_IOC_SPI_MAX {table_max(ioc, 'SPI')}",
        f"#define VR_IOC_UART_MAX {table_max(ioc, 'UART')}",
        f"#define VR_IOC_UART_RX_MASK 0x{rx_mask:X}u   // UARTs whose RX vr::Uart may use: USART interrupt on, no DMA RX",
        f"#define VR_IOC_EXTI_MASK 0x{exti_mask:X}u     // EXTI lines with a labelled pin and the NVIC vector on",
        f"#define VR_IOC_TIMEBASE_SYSTICK {1 if ioc.timebase_systick else 0}      // HAL tick source: {tb}",
        f"#define VR_IOC_FREERTOS {1 if ioc.freertos else 0}              // bus and log mutexes, delay_ms -> vTaskDelay",
        f"#define VR_IOC_ADC_MAX {adc_max(ioc)}",
        f"#define VR_IOC_TIM_MAX {tim_max(ioc)}                 // timers with PWM or encoder channels in the .ioc",
        f"#define VR_IOC_ADC_FREE_MASK 0x{sum(1 << a.num for a in ioc.adcs.values() if not a.owner):X}u   // ADCs vr::AnalogIn may use: single conversion, no scan, no DMA",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "typedef struct { unsigned char pin, adc, channel; } VrIocAdcPin;   // pin: port * 16 + number",
        "#if defined(HAL_ADC_MODULE_ENABLED)",
        "extern ADC_HandleTypeDef* const vr_ioc_adc[VR_IOC_ADC_MAX];",
        "#endif",
        "extern const VrIocAdcPin vr_ioc_adc_pins[];",
        "extern const unsigned vr_ioc_adc_pin_count;",
        "typedef struct { unsigned char pin, tim, channel, mode; } VrIocTimPin;   // mode 1 PWM, 2 encoder",
        "#if defined(HAL_TIM_MODULE_ENABLED)",
        "extern TIM_HandleTypeDef* const vr_ioc_tim[VR_IOC_TIM_MAX];",
        "#endif",
        "extern const unsigned long vr_ioc_tim_clock[VR_IOC_TIM_MAX];   // timer input clock in Hz, 0 = unknown",
        "extern const VrIocTimPin vr_ioc_tim_pins[];",
        "extern const unsigned vr_ioc_tim_pin_count;",
        "extern I2C_HandleTypeDef* const vr_ioc_i2c[VR_IOC_I2C_MAX];",
        "#if defined(HAL_SPI_MODULE_ENABLED)",
        "extern SPI_HandleTypeDef* const vr_ioc_spi[VR_IOC_SPI_MAX];",
        "#endif",
        "extern UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX];",
        "extern UART_HandleTypeDef* const vr_ioc_log_uart;",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        ""])


def render_ioc_c(ioc: Ioc, log_uart: int | None) -> str:
    out = [f"// Generated by tools/ioc.py from {ioc.path.name}. Do not edit.",
           '#include "verino_ioc.h"', ""]
    def table(kind, ctype, name, guard=None):
        buses = [ioc.buses[key] for key in sorted(ioc.buses) if key[0] == kind]
        lines = []
        if guard:
            lines.append(f"#if defined({guard})")
        for b in buses:
            lines.append(f"extern {ctype} {b.handle};")
        init = ", ".join(f"[{b.num}] = &{b.handle}" for b in buses) or "0"
        lines.append(f"{ctype}* const {name}[VR_IOC_{kind}_MAX] = {{{init}}};")
        if guard:
            lines.append("#endif")
        return lines
    out += table("I2C", "I2C_HandleTypeDef", "vr_ioc_i2c") + [""]
    out += table("SPI", "SPI_HandleTypeDef", "vr_ioc_spi", "HAL_SPI_MODULE_ENABLED") + [""]
    out += table("UART", "UART_HandleTypeDef", "vr_ioc_uart") + [""]
    adcs = [ioc.adcs[n] for n in sorted(ioc.adcs)]
    out.append("#if defined(HAL_ADC_MODULE_ENABLED)")
    out += [f"extern ADC_HandleTypeDef {a.handle};" for a in adcs]
    init = ", ".join(f"[{a.num}] = &{a.handle}" for a in adcs) or "0"
    out += [f"ADC_HandleTypeDef* const vr_ioc_adc[VR_IOC_ADC_MAX] = {{{init}}};", "#endif"]
    rows = [f"{{{p.pid}, {a.num}, {ch}}}" for a in adcs for p, ch in a.pins]
    out.append(f"const VrIocAdcPin vr_ioc_adc_pins[] = {{{', '.join(rows) or '{0xFF, 0, 0}'}}};")
    out.append(f"const unsigned vr_ioc_adc_pin_count = {len(rows)};")
    out.append("")
    tims = [ioc.tims[n] for n in sorted(ioc.tims)]
    out.append("#if defined(HAL_TIM_MODULE_ENABLED)")
    out += [f"extern TIM_HandleTypeDef {t.handle};" for t in tims]
    init = ", ".join(f"[{t.num}] = &{t.handle}" for t in tims) or "0"
    out += [f"TIM_HandleTypeDef* const vr_ioc_tim[VR_IOC_TIM_MAX] = {{{init}}};", "#endif"]
    clocks = ", ".join(f"[{t.num}] = {t.clock}ul" for t in tims if t.clock) or "0"
    out.append(f"const unsigned long vr_ioc_tim_clock[VR_IOC_TIM_MAX] = {{{clocks}}};")
    rows = [f"{{{p.pid}, {t.num}, {ch}, 1}}" for t in tims for p, ch in t.pwm]
    rows += [f"{{{p.pid}, {t.num}, {ch}, 2}}" for t in tims for p, ch in t.encoder]
    out.append(f"const VrIocTimPin vr_ioc_tim_pins[] = {{{', '.join(rows) or '{0xFF, 0, 0, 0}'}}};")
    out.append(f"const unsigned vr_ioc_tim_pin_count = {len(rows)};")
    out.append("")
    if log_uart is not None and ("UART", log_uart) in ioc.buses:
        out.append(f"UART_HandleTypeDef* const vr_ioc_log_uart = &huart{log_uart};")
    else:
        out.append("UART_HandleTypeDef* const vr_ioc_log_uart = 0;  /* no console: tools/ioc.py gen --log-uart N */")
    return "\n".join(out) + "\n"


def patch_main(text: str, task_entry: str | None = None, fname: str = "main.c") -> tuple[str, list[str]]:
    """Insert the prototype and the call into USER CODE blocks; idempotent.
    Without an RTOS the call goes at the end of USER CODE 2. With FreeRTOS it goes at the start of
    the default task body (USER CODE 5 in main.c, USER CODE <entry> in freertos.c), because
    USER CODE 2 runs before osKernelStart() and the app never returns."""
    notes = []
    if PROTO not in text:
        m = re.search(r"/\*\s*USER CODE BEGIN (PFP|FunctionPrototypes)\s*\*/\n", text)
        if not m:
            raise SystemExit(f"{fname} has no '/* USER CODE BEGIN PFP */' block")
        text = text[: m.end()] + PROTO + "\n" + text[m.end():]
        notes.append(f"{fname}: prototype added in USER CODE {m.group(1)}")
    if task_entry and CALL not in text:
        m = re.search(rf"/\*\s*USER CODE BEGIN (5|{re.escape(task_entry)})\s*\*/\n", text)
        if not m:
            raise SystemExit(f"{fname} has no USER CODE block in {task_entry}")
        indent = re.match(r"[ \t]*", text[m.end():]).group(0) or "  "
        text = text[: m.end()] + indent + CALL + "\n" + text[m.end():]
        notes.append(f"{fname}: vr_app_main() call added at the start of {task_entry} (FreeRTOS)")
        return text, notes
    if CALL not in text:
        m = re.search(r"\n([ \t]*)/\*\s*USER CODE END 2\s*\*/", text)
        if not m:
            raise SystemExit("main.c has no '/* USER CODE END 2 */' line")
        text = text[: m.start()] + "\n" + m.group(1) + CALL + text[m.start():]
        notes.append("main.c: vr_app_main() call added at the end of USER CODE 2 (after your init code)")
    return text, notes


def locations(ioc: Ioc) -> tuple[Path, Path]:
    base = ioc.path.parent
    src = base / (ioc.get("ProjectManager.MainLocation") or "Core/Src")
    for name in ("Inc", "inc", "include"):  # CubeMX: Core/Src + Core/Inc; PlatformIO: src + include
        if (src.parent / name).is_dir():
            return src, src.parent / name
    return src, (src.parent / "Inc" if src.name == "Src" else src)


def write_if_changed(path: Path, text: str) -> bool:
    if path.is_file() and path.read_text() == text:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return True


def gen(ioc: Ioc, log_uart: int | None, patch: bool) -> list[str]:
    src, inc = locations(ioc)
    report = list(ioc.warnings)
    pins_h, warns = render_pins_h(ioc)
    report += warns
    for path, text in ((inc / "pins.h", pins_h), (inc / "verino_ioc.h", render_ioc_h(ioc)),
                       (src / "verino_ioc.c", render_ioc_c(ioc, log_uart))):
        report.append(f"{'wrote' if write_if_changed(path, text) else 'unchanged'} {path.relative_to(ioc.path.parent)}")
    for (k, n), b in sorted(ioc.buses.items()):
        if k == "UART" and "RX" in b.pins and not uart_rx_ok(b):
            report.append(f"USART{n} RX is not available to vr::Uart ({'DMA RX in the .ioc' if b.dma_rx else 'enable the USART global interrupt in NVIC'})")
    if log_uart is None:
        report.append("no log console: vr::log prints nothing (choose one with --log-uart N)")
    if not ioc.timebase_systick:
        report.append(f"HAL tick from {ioc.get('NVIC.TimeBase')}: vr::micros uses the DWT cycle counter (Cortex-M3/M4/M7) instead of SysTick")
    for a in ioc.adcs.values():
        if a.owner:
            report.append(f"{a.peripheral} is not available to vr::AnalogIn ({a.owner} in the .ioc): read it with the HAL handle {a.handle}")
    if patch:
        target = src / "main.c"
        entry = ioc.default_task[0] if ioc.freertos else None
        if ioc.freertos and target.is_file() and not re.search(
                rf"void\s+{re.escape(entry)}\s*\(", target.read_text()):
            target = src / "freertos.c"   # CubeMX option: tasks in a separate file
        if target.is_file():
            text, notes = patch_main(target.read_text(), entry, target.name)
            if notes:
                target.write_text(text)
            report += notes or [f"{target.name}: already patched"]
        else:
            report.append(f"{target} not found: call vr_app_main() from your main() after MX_*_Init()"
                          + (" -- with FreeRTOS, from the default task" if ioc.freertos else ""))
    return report


INI = """; Generated by tools/ioc.py init from {ioc}: a CubeMX / STM32CubeIDE project built with PlatformIO.
; CubeMX owns Core/ (HAL config, clock, init, startup, system file); Verino adds pins.h,
; verino_ioc.[ch] and one call in main.c. Re-run `python tools/ioc.py gen {ioc}` after CubeMX changes.
[platformio]
src_dir = {src}

[env:{env}]
platform = ststm32@20.1.0
board = {board}
framework = stm32cube
platform_packages = platformio/toolchain-gccarmnoneeabi@~1.120301.0
board_build.stm32cube.custom_config_header = yes
board_build.stm32cube.custom_system_setup = yes
{ldscript}custom_verino_pins = ioc
build_flags = -I{inc}
lib_deps = {verino}
extra_scripts = pre:tools/verino_pre.py
"""


def init(ioc: Ioc, board: str, log_uart: int | None, verino: str) -> list[str]:
    base = ioc.path.parent
    report = gen(ioc, log_uart, True)
    src, inc = locations(ioc)
    lds = sorted(base.glob("*_FLASH.ld"))
    tools = base / "tools"
    tools.mkdir(exist_ok=True)
    shutil.copyfile(ROOT / "tools" / "verino_pre.py", tools / "verino_pre.py")
    report.append("copied tools/verino_pre.py")
    ini = base / "platformio.ini"
    if ini.exists():
        report.append("platformio.ini exists: left unchanged")
    else:
        ini.write_text(INI.format(
            ioc=ioc.path.name, src=src.parent.relative_to(base).as_posix() if src.name == "Src" else src.relative_to(base).as_posix(),
            env=re.sub(r"\W", "_", (ioc.get("ProjectManager.ProjectName") or "app").lower()), board=board,
            ldscript=f"board_build.ldscript = {lds[0].name}\n" if lds else "",
            inc=inc.relative_to(base).as_posix(), verino=verino))
        report.append("wrote platformio.ini")
    if src.name == "Src" and (src.parent / "Startup").is_dir():
        report.append(f"startup file in {src.parent.name}/Startup is compiled because src_dir = {src.parent.name}")
    return report


def show(ioc: Ioc) -> dict:
    return {
        "mcu": ioc.get("Mcu.UserName"), "family": ioc.family, "cubemx": ioc.get("MxCube.Version"),
        "timebase": ioc.get("NVIC.TimeBase", "SysTick_IRQn"),
        "gpio": [{"pin": p.name, "label": p.label, "signal": p.signal} for p in ioc.pins if p.label],
        "buses": [{"bus": f"{k}{n}", "handle": b.handle, "pins": {r: p.name for r, p in b.pins.items()},
                   **({"irq": b.irq, "dma_rx": b.dma_rx, "vr_uart_rx": uart_rx_ok(b)} if k == "UART" else {})}
                  for (k, n), b in sorted(ioc.buses.items())],
        "exti_irq": sorted(ioc.exti_irq), "warnings": ioc.warnings,
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("gen", "init", "show"):
        p = sub.add_parser(name)
        p.add_argument("ioc", type=Path)
        if name != "show":
            p.add_argument("--log-uart", type=int, help="USART/UART number for vr::log (default: none)")
        if name == "gen":
            p.add_argument("--no-patch", action="store_true", help="do not touch main.c")
        if name == "init":
            p.add_argument("--board", required=True, help="PlatformIO board id with the same product line")
            p.add_argument("--verino", default="https://github.com/muskec06/verino.git", help="lib_deps entry for Verino")
        if name == "show":
            p.add_argument("--json", action="store_true")
    a = ap.parse_args(argv)
    ioc = parse(a.ioc.resolve())
    if a.cmd == "show":
        data = show(ioc)
        print(json.dumps(data, indent=2) if a.json else "\n".join(f"{k}: {v}" for k, v in data.items()))
        return 0
    if a.log_uart is not None and ("UART", a.log_uart) not in ioc.buses:
        print(f"error: USART{a.log_uart} is not enabled in {ioc.path.name}", file=sys.stderr)
        return 2
    report = gen(ioc, a.log_uart, not a.no_patch) if a.cmd == "gen" else init(ioc, a.board, a.log_uart, a.verino)
    print("\n".join(report))
    return 0


if __name__ == "__main__":
    sys.exit(main())
