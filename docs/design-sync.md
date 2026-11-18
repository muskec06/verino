# Design sync process

Verino's design is produced in **design sessions** (a Claude chat with the maintainer, documents in Turkish) and implemented in **coding sessions** (Claude Code in this repository, English). This file defines how the two stay in sync, in both directions, without loading the whole design into every coding session.

## Ownership

| Path | Owner | Coding sessions may |
| --- | --- | --- |
| `docs/design/`, `docs/adr/`, `docs/architecture.md`, `docs/tr/`, `docs/DESIGN_VERSION` | Design session | Read only; propose changes with change notes |
| `docs/plan/phase-*.md` | Design session writes tasks | Tick tasks, add lines under "Parked" |
| `docs/changes/` | Coding session | Create and update change notes |
| `docs/STATUS.md` | Coding session | Rewrite at the end of every session (`/handoff`) |
| Code, data, tests, template, skills | Coding session | Everything within the current phase |

Typos and broken links in design files may be fixed directly.

## Design → code: decisions.yaml and the design check

`docs/design/decisions.yaml` is the executable summary of the design document. Each decision has a stable ID, the design version that introduced it, its phase, and checks (`file`, `grep`, `absent`).

- `python tools/design_check.py` evaluates every decision: `ok`, `fail` (enforced for the current phase and not met), `planned` (future phase), `manual` (no automatic check).
- `python tools/design_check.py --since <rev>` lists decisions added, changed or removed since a git revision. After a design sync, run it against the previous sync commit to see exactly what changed in the design.
- CI runs the check on every push. A new `fail` is either fixed in code or answered with a change note.
- Checks verify structure and forbidden patterns, not behaviour. Behaviour is covered by tests and the phase plan's acceptance criteria.

## Code → design: change notes

When implementation must differ from the design, the coding session does not edit design files. It writes `docs/changes/NNNN-title.md` from the template (`/change-note`):

- Status: `proposed` → `accepted` / `rejected` → `incorporated`; `applied-pending-review` when the work was blocked and the change is already in the code.
- The note names the affected design section and decision IDs, quotes the current design and says what was measured or found.
- Local decisions that touch no design text need no note; they go into `docs/STATUS.md`.

## Session handoff

`/handoff` rewrites `docs/STATUS.md` (design version, phase, current task, done since last sync, change notes awaiting review, open questions, risks; under ~80 lines) and prints the output of `design_check.py`.

## Design sync, step by step

1. Maintainer brings to the design session: `docs/STATUS.md`, change notes that are `proposed` or `applied-pending-review`, and the last `design_check.py` output. (Or the design session reads the repository directly.)
2. The design session updates the design document, accepts or rejects notes, and returns: updated `decisions.yaml`, `DESIGN_VERSION`, a new ADR, and the next or updated phase plan.
3. Maintainer (or Claude Code with `/design-sync`) commits them as `docs: design sync vX.Y`, marks incorporated notes, and runs `design_check.py --since <previous sync commit>` to turn added or changed decisions into tasks.
