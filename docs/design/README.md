# Design

The design is written and maintained in design sessions (a Claude chat with the maintainer), in Turkish:

- **Design document v0.4:** https://claude.ai/artifact/MTzAqJrb5UnRPUPDbjmZUe
- **Measurements and comparisons:** https://claude.ai/artifact/3a95pdnbw64djcaMGYaNKc

What lives in the repository:

| File | Role |
| --- | --- |
| `decisions.yaml` | Executable summary of the design: one entry per decision with a stable ID (`D-NNN`), phase and checks. `tools/design_check.py` runs the checks. |
| `../DESIGN_VERSION` | Design version the repository implements. Must equal `design_version` in `decisions.yaml`. |
| `../adr/` | One ADR per design version with the decisions and their reasons. |
| `../plan/phase-*.md` | Tasks of the current phase. |

Coding sessions do not edit this folder. They write change notes in `../changes/`.
