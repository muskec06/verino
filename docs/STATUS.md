# Status

<!-- Rewritten by the coding session at the end of every session (/handoff). Keep under ~80 lines. -->

- **Design version:** 0.4
- **Phase:** A — Core flow on two chips
- **Current task:** A-02 — Core basics + native backend
- **Last updated:** 2026-11-19

## Done since last design sync

- A-01: repository rebuilt for design v0.4 (AGENTS.md, CLAUDE.md, skills, design check, template, CI).
- Prototype Core (from the measurement work) moved to `src/`; `examples/weather` builds:
  BlackPill F411 12 276 B flash, ESP32 (esp32dev, -Os) 172 855 B flash.
- `tools/pins.py` solver with Espressif esp-gpio-tool data and board tables for esp32dev and esp32-s3-devkitc-1.
- `tools/design_check.py` + `docs/design/decisions.yaml` (23 decisions).

## Change notes awaiting review

- 0001 — compiler flags must come from a project pre-script, not the library extraScript (applied-pending-review).

## Open questions for the design session

- None blocking. 0001 changes the wording of D-013 and the PlatformIO section of the design document.

## Risks / blockers

- `espins-cli check` has not been run yet (A-06).
- PlatformIO did not pick up `examples/weather/lib/*` automatically when Verino is linked with `symlink://../..`; the example lists the drivers in `lib_deps`. Re-check with a normal user project (A-08).
- Prototype code has only been compiled, never run on hardware (A-12).
