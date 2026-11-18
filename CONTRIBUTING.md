# Contributing to Verino

Thanks for your interest! Verino is in **phase A (pre-alpha)**. The most valuable contributions right now are drivers, board tables, measurements and real-hardware reports.

## Good first contributions

- **Board tables** (`chipdata/boards/<board>.yaml`): module flash/PSRAM pins, console, on-board LED, default I2C pins, each with its source (board user guide, schematic).
- **Drivers** following `.claude/skills/port-driver/SKILL.md` (4 mandatory rules).
- **Hardware reports:** "example X ran on board Y" with the serial log; this moves a driver to the `hardware` level.
- **Measurements:** `pio run -t size` numbers for new boards or SDK versions.

Chip pin data in `chipdata/espressif/` is Espressif's esp-gpio-tool data. Do not edit it here; report mismatches upstream.

## Before a large PR

Read [`AGENTS.md`](AGENTS.md) and the current plan [`docs/plan/phase-a.md`](docs/plan/phase-a.md). Design changes start as an issue or a change note (`docs/changes/`), not as a PR that edits `docs/design/`.

## Checks

```bash
pip install pyyaml pytest platformio
pytest -q
python tools/design_check.py
cd examples/weather && pio run
```

## Commits and sign-off

[Conventional Commits](https://www.conventionalcommits.org/) (`feat(core): add I2cDevice`), one topic per PR, signed off (`git commit -s`, Developer Certificate of Origin). By contributing you agree your work is licensed under Apache-2.0.
