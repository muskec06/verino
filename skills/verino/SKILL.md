---
name: verino
description: Build an ESP32 or STM32 firmware project with Verino from a one-sentence brief - choose pins, find or port drivers, write the code, build, test and upload with PlatformIO, asking the user as little as possible. Use when the user wants a new embedded project on ESP32/STM32, mentions Verino, or gives a device brief like "ESP32-S3 greenhouse station with BME280 and an OLED".
---

# Verino project flow

You run the whole flow. Ask the user only in the four cases below; every other choice goes into `DECISIONS.md` with one line of reason.

**Ask only when:** (1) the brief or chip is missing and cannot be guessed; (2) a step is irreversible, public or paid (upload needs a connected board, `git push`, PR, publish, buying parts); (3) safety: mains voltage, Li-ion charging, motors, heaters; (4) a driver's licence is not MIT/BSD/Apache/zlib.

## 1. Brief and chip

Write `verino.yaml` (project, board, wifi, devices, pins). Copy `template/` from the Verino repository into the project: `platformio.ini` (pick `platformio.esp32.ini` or `platformio.stm32.ini`), `tools/verino_pre.py`, `sdkconfig.defaults` (ESP32), `.claude/settings.json`, `.mcp.json`, `CLAUDE.md`, `DECISIONS.md`, `src/app.cpp`. Board unknown to Verino but known to PlatformIO (`pio boards <name>`): add a board table first (`chipdata/boards/`), with its source.

## 2. Pins

- **ESP32:** `python tools/pins.py solve verino.yaml --out include/pins.h --check-yaml build/pins.check.yaml`, then `espins-cli check build/pins.check.yaml`. On an error change the roles or lock a pin and solve again; write warnings (strapping, shared pins) to `DECISIONS.md`.
- **STM32:** the user's `.ioc` (CubeMX) is the pin tool. Set `custom_verino_pins = ioc`; `tools/ioc.py` writes `include/pins.h`, `src/verino_ioc.c` and two lines in `main.c`. No `.ioc`: use the board's stand-alone defaults and say so in `DECISIONS.md`.

## 3. Drivers

For each device: `verino-drivers` → vendor C driver → PlatformIO/Arduino library → ESP-IDF component → GitHub. Port with the `port-driver` rules (in the Verino repository: `.claude/skills/port-driver/SKILL.md`). Vendored drivers go into `lib/<name>/`.

## 4. Code and build

Write `src/app.cpp` with `VR_APP()`, Core objects at file scope (they start automatically) and `vr::begin(driver, ...)`. Blocking reads with timeouts by default; `vr::Every` for periodic work; `trigger()`/`ready()` for slow sensors; interrupts only set flags. Use the SDK directly for Wi-Fi and RTOS.

```bash
pio run            # build
pio check          # static analysis
pio test -e native # host tests
pio run -t size    # flash/RAM, write the numbers into DECISIONS.md
```

## 5. Test and upload (end of the flow, once)

Ask the user to connect the board, then `pio run -t upload` and `pio device monitor`; read the `VR_SELFTEST` lines. Report what passed and what needs a look.

## 6. Publish (ask first)

Commit locally. Push, PR to `verino-drivers` for new drivers, or release only after the user says yes.
