---
description: End-of-session handoff; rewrite docs/STATUS.md for the next design sync
---
Prepare the session handoff.

1. Read `docs/STATUS.md`, the current phase plan (`docs/plan/phase-*.md`) and `docs/changes/README.md`. Run `python tools/design_check.py`.
2. Check `git log` since the last `docs: design sync` commit for what was done.
3. Rewrite `docs/STATUS.md` (do not append) following its existing headings: design version (from `docs/DESIGN_VERSION`), phase, current task, done since last design sync, change notes awaiting review, open questions for the design session, risks/blockers. Keep it under 80 lines, factual, no prose padding.
4. If any implementation decision deviated from the design without a change note, create the note first (same rules as `/change-note`).
5. Under "Risks / blockers" list every `fail` from the design check that is not fixed, with its decision ID.
6. Finally print the list of files the maintainer should bring to the design session: `docs/STATUS.md` plus change notes that are `proposed` or `applied-pending-review`.
