# 0020: Core names and diagnostics for code that LLMs write

- **Status:** applied-pending-review
- **Date:** 2026-12-02
- **Design version:** 0.4
- **Phase / task:** Phase C / Simora workbench assistant evaluations
- **Affects:** decision D-001 (Verino Core is a light Arduino-like C++17 API) in `docs/design/decisions.yaml`

## What the design says

Verino Core is a light Arduino-like C++17 API (D-001). Bus calls return `vr::Err`, an enum class; `Pin::write`
takes a bool; `I2cDevice` has `write`, `write_reg`, `read_reg` and `read`.

## What we need instead

Three small additions to `src/verino.h`, no change to existing behaviour:

- `vr::High` and `vr::Low` (`inline constexpr bool`), so `pin.write(vr::High)` compiles.
- `operator!` for `vr::Err` only (constrained with `enable_if`), which fails with
  `static_assert: vr::Err is not a bool: write err == vr::Err::Ok or err != vr::Err::Ok`.
- `I2cDevice::write_read(w, wn, r, rn)`, forwarding to `I2c::write_read` with the device address.

## Why

Simora's evaluations of the workbench assistant (models writing Verino apps from a request) measured where
failed builds come from: of 36 failed builds with a visible error, 30 were Verino-specific. The API ones:
`vr::Err` used as a bool (`if (!err)`), `vr::High`, `I2cDevice::write_read` (`did you mean write_reg?`). Ok is
Err's first value, so a bool reading would invert the meaning: the error must say what to write instead.
The pins.h names (14 builds) are fixed on the Simora side (the failed build lists the names the parts give).
Report: simora `docs/evals/2026-12-02-prompt-v4.md`.

## Impact

Header only. Measured: examples/weather builds for both boards (BlackPill RAM 1992 B, Flash 14824 B);
native tests 146 (new: I2cDevice::write_read, write(vr::High/Low)). `operator!` cannot reach other types: a
check compiled `if (!optional)` and `if (!bool)` with `using namespace verino` (ok) and `!err` (the message).

## Questions for the design session

- Keep `vr::High`/`vr::Low` in Core, or only in the Arduino layer (D-0xx custom_verino_arduino)?
