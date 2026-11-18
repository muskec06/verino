## What and why

<!-- One topic per PR. Link the issue or plan task, e.g. "Closes #12" or "A-03". -->

## Checklist

- [ ] `pytest -q` and `python tools/design_check.py` pass (no new `fail`)
- [ ] `examples/weather` builds for `blackpill_f411ce` and `esp32dev`
- [ ] Size claims quote `pio run` Flash/RAM lines
- [ ] Deviations from the design have a change note in `docs/changes/`
- [ ] Hardware facts cite their source; new drivers meet the 4 mandatory rules
- [ ] Commits are signed off (`git commit -s`)
