---
description: Record a deviation from the design as a change note instead of editing design docs
argument-hint: <short title>
---
Create a change note for: $ARGUMENTS

1. Read `docs/design-sync.md` and `docs/changes/TEMPLATE.md`.
2. Use the next free number in `docs/changes/` and a kebab-case title.
3. Fill every section concisely; cite the design document section and the decision IDs (`docs/design/decisions.yaml`), quote the current design in 1–3 lines, and include the measurement or error that motivates the change.
4. Status is `proposed`, or `applied-pending-review` only if the work is blocked without it and you already implemented it.
5. Add a row to the table in `docs/changes/README.md`.
6. Do not edit `docs/design/`, `docs/adr/`, `docs/architecture.md`, `docs/tr/` or `docs/DESIGN_VERSION`.
7. Add the note to "Change notes awaiting review" in `docs/STATUS.md`.
