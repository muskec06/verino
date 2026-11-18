# Architecture overview (design v0.4)

Full design (Turkish): https://claude.ai/artifact/MTzAqJrb5UnRPUPDbjmZUe · decisions: [`design/decisions.yaml`](design/decisions.yaml) · ADRs: [`adr/`](adr/)

## Flow

A user opens Claude Code in an empty folder and writes one sentence ("Verino on ESP32-S3: greenhouse station with BME280, OLED and a fan relay"). The `verino` skill runs:

1. **Brief and chip** → `verino.yaml`, project from `template/`.
2. **Pins** → ESP32: `tools/pins.py solve` + Espressif `espins-cli check`; STM32: `.ioc` + CubeMX (`tools/ioc.py`).
3. **Drivers** → `verino-drivers` first, then vendor C drivers, PlatformIO/Arduino libraries, ESP-IDF components, GitHub; port with the compat layer or natively.
4. **Code and build** → `pio run`, `pio check`, `pio test -e native`, `pio run -t size`.
5. **Test and upload** (the only hardware step) → `pio run -t upload`, `pio device monitor`, `VR_SELFTEST`.
6. **Publish** (asks first) → commit, push, PR to `verino-drivers` for new drivers.

Claude asks only for: missing brief/chip, irreversible or paid steps, safety, licence. Everything else goes into `DECISIONS.md`.

## Pieces

| Piece | Where |
| --- | --- |
| Verino Core (`vr::`): `Pin`, `I2c`/`I2cDevice`, `Spi`/`SpiDevice`, `Uart`, `Every`, `log`, `format`, `begin`; bus descriptors `I2cBus`/`SpiBus`/`UartBus` from `pins.h`; backends `espidf`, `stm32cube`, `stm32cube_ioc`, `native` | `src/` |
| Project pre-script (flags per chip family) | `tools/verino_pre.py`, `chipdata/families.json` |
| ESP32 pin solver | `tools/pins.py`, `chipdata/boards/`, `chipdata/espressif/` (esp-gpio-tool data) |
| Design check | `tools/design_check.py`, `docs/design/decisions.yaml` |
| User skill and project template | `skills/verino/`, `template/` |
| Drivers | `verino-drivers` repository (phase A), prototypes in `examples/weather/lib/` |

## Phases

A core flow on two chips · B manual pins, PWM/ADC/DMA, full Arduino compat, caps adapters · C emulators (Wokwi, Renode), differential tests, test rig · D full autonomy (LLM picks chip and sensors; BOM approval is the only human gate).
