# 0009: the simulator repository is renamed from Tezgah to Simora

- **Status:** applied-pending-review
- **Date:** 2026-11-27
- **Design version:** 0.4
- **Phase / task:** Phase C / housekeeping
- **Affects:** design document and `docs/design/` (the "Phase C split" decision and two review notes)

## What the design says

The emulator and device models live in a separate product repository with the codename "Tezgah".

## What we need instead

The product is named **Simora** (also the planned commercial name). The repository, the Python package
(`python -m simora`), environment variables (`SIMORA_*`), the report key (`simora`) and the `library.json`
`simora` compatibility key all use the new name. Everything outside the protected design files is updated.

## Why

The maintainer chose the name on 2026-11-27. The trademark and domain check is still open on the Simora side.

## Left for the next design sync

`docs/design/decisions.yaml` (the "Phase C split" title) and `docs/design/review-2026-11-20-*.md` still say
"Tezgah"; they are protected, so they were not edited here. Saved hardware or simulator reports that carry the
old `tezgah` key are not read by `tools/hwcheck.py` any more; regenerate them.
