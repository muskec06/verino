# Phase C — sim level, rig and loose ends

<!-- Source: design document, phase C direction, and decision D-049 (20 Nov 2026). The emulator, device
     models and scenario runner are built in the separate Tezgah repository (codename; ../tezgah, S0..S2).
     Verino's side of phase C is small: consume Tezgah's report, keep the hardware rig, close open items. -->

## Tasks

- [ ] **C-01 `sim` level contract.** Verino reads Tezgah's `report.json` (result, steps, engine and model
  versions); `tools/hwcheck.py` gains a `--sim` path that promotes a driver to `sim` when its scenario
  passes. Waits for Tezgah S1 (formats fixed); a fake report in the tests until then.
- [ ] **C-02 Board file export.** `pio run -t sim-board` writes Tezgah's `board.yaml` from `verino.yaml` and
  the solved pins (chip, parts, buses, addresses).
- [ ] **C-03 Driver scenarios.** Each driver example in verino-drivers gets a scenario next to it
  (BME280, SSD1306, LIS3DH first); nightly CI job once Tezgah S2 exists.
- [ ] **C-04 Hardware rig (HIL).** One board per family on a USB hub, `tools/hwcheck.py` runs the A-12 kit
  unattended; results feed Tezgah's model parity. Needs hardware and the maintainer.
- [x] **C-05 Interrupt callbacks without a parameter.** `on_falling([] { ... })` next to the `void*` form.
  - Done 2026-11-20: `Pin::on_falling/on_rising` and `Timer` take `[] { ... }`; the function pointer rides in the
    context slot (no heap); `nullptr` stays unambiguous, a null plain callback is refused like a null one.
    Cost of the thunk: weather +4 B on BlackPill (14 448 B), +12 B on ESP32 (157 623 B); examples use the new form.
- [x] **C-06 `custom_verino_lto`.** Implement and measure, or remove the claim from the design.
  - Done 2026-11-20: `custom_verino_lto = yes` (stm32cube only) adds `-flto` to every compile and repeats
    `-Os -ffunction-sections -fdata-sections` on the link line. Without the link-line flags LTO made the
    firmware 17 % bigger (code is generated at link time, so `--gc-sections` had one big section). Weather on
    the BlackPill 14 448 -> 12 136 B (-16 %); `tests/renode` 12 140 -> 10 972 B and 8/8 on the LTO ELF;
    the Tezgah BME280 scenario passes on an LTO build (12 552 -> 9 952 B). Opt-in until A-12 checks it on
    hardware; ESP-IDF ignores it with a message.

## Not in Verino

Engine adapter, device models, scenario runner, MCP server, hosted service: Tezgah (`docs/design.md` there).
`tests/renode` stays here as a regression test of the STM32 backend.
