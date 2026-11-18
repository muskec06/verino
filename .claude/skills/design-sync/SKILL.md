---
name: design-sync
description: Bring the repository in line with a new or changed Verino design version. Use when docs/DESIGN_VERSION, docs/design/decisions.yaml or a docs/adr file changed (a "docs: design sync" commit or a zip from the design session), when the user says the design was updated, or when design_check.py reports failures.
---

# Design sync (coding side)

The design session returns new design files. Your job is to find out exactly what changed, turn it into work, and report back what does not fit. You do not edit design files.

## 1. Find the change

```bash
git log --oneline -- docs/DESIGN_VERSION docs/design docs/adr | head -5
python tools/design_check.py --since <previous design-sync commit>   # added / changed / removed decision IDs
git diff <previous design-sync commit> -- docs/design/decisions.yaml docs/plan
```

If the maintainer gave you files instead of a commit: copy them into `docs/design/`, `docs/adr/`, `docs/plan/` and `docs/DESIGN_VERSION`, then commit them alone as `docs: design sync vX.Y` before anything else.

## 2. Evaluate the repository

```bash
python tools/design_check.py
```

For every decision ID from step 1:

- `fail` → the code does not follow the new design. Add a task to the current phase plan only if the design session did not already add one ("Parked" is not the place for it); otherwise start on the existing task.
- `planned` → later phase; nothing to do.
- `manual` → read the decision and the linked design section; check by reading code. Note the result in `STATUS.md`.
- removed → delete code that existed only for that decision, if any, in its own commit.

## 3. Change notes

Mark notes the design session accepted as `incorporated` in `docs/changes/README.md` and in the note. Rejected notes: revert the code if it was `applied-pending-review`, then mark `rejected`.

## 4. Report

Rewrite `docs/STATUS.md` (`/handoff` format). In "Done since last design sync" list the decision IDs handled. In "Open questions" list anything in the new design that contradicts a measurement or cannot be implemented as written; write a change note for each.

Never edit `docs/design/`, `docs/adr/`, `docs/architecture.md`, `docs/tr/`, `docs/DESIGN_VERSION` yourself except when copying files the design session produced.
