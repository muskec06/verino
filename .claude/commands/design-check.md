---
description: Report how the repository matches the design decisions (docs/design/decisions.yaml)
argument-hint: "[git revision to diff decisions against]"
---
1. Run `python tools/design_check.py`. If $ARGUMENTS is given, also run `python tools/design_check.py --since $ARGUMENTS`.
2. Summarize in at most 15 lines: counts (ok / fail / planned / manual), every `fail` with its decision ID and the one-line reason, and for each failure whether a plan task or a change note already covers it.
3. Do not change any file. If a failure has neither a task nor a note, say which one you would create.
