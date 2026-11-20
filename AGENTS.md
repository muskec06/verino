# AGENTS.md — Verino

Root instructions for every agent (Claude Code, Codex, ...) and human contributor in this repository.

Verino is a light Arduino-like C++17 layer (`vr::`) over ESP-IDF and STM32Cube, distributed as a PlatformIO library, plus the tools and skill that let Claude build a firmware project from one sentence with minimal human help.

- Design (Turkish, source of truth): https://claude.ai/artifact/MTzAqJrb5UnRPUPDbjmZUe
- Decisions, executable: `docs/design/decisions.yaml` · check: `python tools/design_check.py`
- Current plan: `docs/plan/phase-c.md` · status: `docs/STATUS.md` · process: `docs/design-sync.md`

## Start of every session

1. Read `docs/STATUS.md` and `docs/plan/phase-c.md`; take the current or next unticked task.
2. Run `python tools/design_check.py`. A `fail` that is not listed under "Risks" in `STATUS.md` is the first thing to fix or to explain in a change note.
3. If `docs/DESIGN_VERSION` changed since the last session, run the `design-sync` skill first.

## Autonomy

Decide and continue. Do not ask for plan approval, do not stop for choices you can make from the design, the data or a measurement. Write non-obvious choices into the task's commit message or `docs/STATUS.md`.

Ask the user only when:

1. the task or a hardware fact cannot be found in the repository, the design or a datasheet you can read;
2. a step is irreversible, public or paid: `git push`, opening a PR, publishing a package, buying hardware, deleting data;
3. safety is involved: mains voltage, Li-ion charging, motors, heaters;
4. a licence is not permissive (GPL, LGPL, unknown, "no licence").

Uploading to a board also needs the user (the board must be connected); everything else that needs hardware waits for task A-12.

## Rules

- **The tool decides, the LLM proposes.** Pin, memory and compatibility rules live in code and data (`tools/`, `chipdata/`), never only in skill prose.
- **No invented hardware facts.** Chip data comes from vendor sources (`chipdata/espressif/` is esp-gpio-tool data, unchanged). Board facts in `chipdata/boards/` name their source in a comment. If you cannot source a fact, ask (case 1).
- **Measure, don't assume.** Size, flags and behaviour claims are backed by `pio run`, `pio run -v`, `pio run -t size` or a test. Put numbers in commit messages or change notes.
- **Core is strict, drivers are flexible.** Core: C++17, no heap, no exceptions, no RTTI, no `virtual` bus interfaces, no `std::function`, no `printf` family, every bus call has a timeout. Drivers: the 4 mandatory rules in `.claude/skills/port-driver/SKILL.md`.
- **Same app on every chip.** Examples and user code contain no `#if` for the chip; board differences live in generated `pins.h`.
- **English everywhere** in the repository (code, comments, docs, commits), except `docs/tr/`. Reply to the user in their language.

## Layout

```text
src/                     Verino Core: verino.h, format.cpp, autobegin.cpp, backends/{espidf,stm32cube,stm32cube_ioc,native}.cpp
tools/                   verino_pre.py (project pre-script), library_build.py, pins.py, design_check.py, update_espressif_data.py
chipdata/                espressif/ (esp-gpio-tool targets, do not edit), boards/, families.json
examples/weather/        same app.cpp for blackpill_f411ce and esp32dev; prototype drivers in lib/
examples/briefs/         verino.yaml examples for the pin solver
template/                files copied into a new user project
skills/verino/           user-facing skill (installed into Claude Code by users)
.claude/                 settings, commands (/change-note, /handoff, /design-check), skills (design-sync, port-driver)
tests/                   pytest for tools/; tests/native/ PlatformIO Unity tests on the host
docs/                    design/, adr/, plan/, changes/, STATUS.md, design-sync.md
```

Ask before adding a top-level folder that is not in this list (`bench/` is planned in A-11).

## Commands

```bash
pip install pyyaml pytest platformio          # tools and build
pytest -q                                     # tools tests
cd tests/native && pio test -e native         # Core tests on the host (driver tests live in verino-drivers)
python tools/drivers.py --repo ../verino-drivers check ../verino-drivers   # driver rules + index
VERINO_DRIVERS=../verino-drivers tests/e2e/run.sh   # with a local drivers clone
cd tests/native && pio test -e native_trace     # VR_I2C_TRACE round trip
python tools/hwcheck.py check examples/weather <saved.log> -e esp32dev   # a board log without the board (docs/hw-check.md)
python bench/size/run.py --compare bench/size/results.json   # sizes against the last release
python tools/design_check.py                  # design conformance
python tools/pins.py solve examples/briefs/greenhouse-s3.yaml
cd examples/weather && pio run                # both boards (also examples/buses, examples/rtos)
cd tests/cubemx_f411 && pio run               # CubeMX-mode backend build check
python tools/ioc.py gen tests/cubemx_f411/blackpill.ioc --log-uart 1   # regenerate the fixture (pytest checks it is current)
tests/families/expect_fail.sh                 # unsupported stand-alone chips stop with the CubeMX hint
tests/e2e/run.sh                              # the verino skill flow from the template, ESP32-S3 (slow)
python tools/update_stm32_af.py --help        # regenerate the STM32 pin AF table
pio run -e blackpill_f411ce -t size
pio run -e blackpill_f411ce -v | grep app.o   # verify flags on project sources
```

## Definition of done

Tests green, `design_check.py` without new `fail`, both example boards build, the plan task ticked, `STATUS.md` updated at the end of the session (`/handoff`). Conventional Commits (`feat(core): add I2cDevice`), one purpose per commit, signed off (`git commit -s`).

## Design ownership

Do not edit `docs/design/`, `docs/adr/`, `docs/architecture.md`, `docs/tr/` or `docs/DESIGN_VERSION`. When the code has to differ from the design, write a change note (`/change-note`) and continue if the work is not blocked. Details: `docs/design-sync.md`.

## Links

Use `https://verino.dev` or relative links; do not hard-code `github.com/<owner>/verino` (the repository moves from `muskec06/verino` to `verino-dev/verino`).
