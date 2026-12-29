# 0036: Every PlatformIO platform has a version

- **Status:** applied-pending-review
- **Date:** 2026-12-29
- **Design version:** 0.4
- **Phase / task:** Phase C, asked by the owner
- **Affects:** `platformio.ini` of the template, the examples, the tests and what `tools/ioc.py` writes; verino-drivers `tests/hw`

## What the design says

`espressif32` has a version (D-005); `ststm32`, `nordicnrf52`, `nxpimxrt` and `native` had none.

## What we need instead

`ststm32@20.1.0`, `nordicnrf52@11.1.0`, `nxpimxrt@7.7.0`, `native@1.2.1`: the versions that everything was built and simulated with.
`tests/test_platform_versions.py` asks for exactly one version of each.

## Why

Without a version a new computer takes the newest platform, with another HAL or compiler than the one that was tried, and a build can break without a change of ours.

## Impact

No code changed. A project that exists keeps its line until its owner changes it. An update is one commit for all projects, after a full simulator run.

## Questions for the design session

- None.
