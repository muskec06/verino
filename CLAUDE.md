@AGENTS.md

# Notes for Claude Code

- `AGENTS.md` (imported above) is the root instruction file; it wins over anything here.
- Start of session: `docs/STATUS.md` → `docs/plan/phase-c.md` → `python tools/design_check.py`. If `docs/DESIGN_VERSION` changed since the last `docs: design sync` commit you know of, use the `design-sync` skill before coding.
- Work autonomously inside the current task. Do not enter plan mode to ask for approval; write the plan into your first message and start.
- Porting or writing a driver: use the `port-driver` skill.
- ESP32 build, flash and crash work: use the user's `esp-platformio` skill if it is installed.
- Summarize long output (`pio run`, `pytest`); show full logs only on failure. For size claims always quote the `pio run` Flash/RAM lines.
- Reply to the user in Turkish if they write in Turkish; everything written into the repository is English.
- Commands: `/design-check` (conformance report), `/change-note <title>` (deviation from design), `/handoff` (end of session).
- End every task with three lines: files changed, checks run (`pytest`, `design_check`, `pio run`), plan item ticked.
