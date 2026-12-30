# 0040: One app for every chip, held by a check

- **Status:** proposed
- **Date:** 2026-12-30
- **Design version:** 0.4
- **Phase / task:** Phase C, from the owner's draft of an effect layer (after 0039)
- **Affects:** `examples/button`, `examples/sleep`, `examples/settings`, `tools/design_check.py`, new `tests/short_names`, `skills/verino`

## What the design says

The same application source runs on every board; what differs is in pins.h. Nothing checked it, and three examples had grown chip `#if`s: `button` chose its pins in six
branches, `sleep` in three, `settings` included four SDK headers to restart.

## What we need instead

- `button` and `sleep` take their pins from `boards/<board>/pins.h`, `settings` calls `vr::restart()`.
- `design_check.py` has a row of its own, `APP-1`: no chip `#if` and no `port * 16 + pin` in `examples/*/src`. The examples that reach the network by Wi-Fi on one chip and by a
  W5500 on another are the exception, by name in `TWO_WAYS`; a test takes a name off the list when it no longer needs to be there. `#ifndef VR_WIFI_SSID` and the like are defaults, not chip `#if`s.
- An application may say `using namespace vr;`. Core, drivers, headers and what the assistant writes keep `vr::`. With the namespace open, the C library's `log()` needs `std::log()`,
  and the Arduino layer does not go with it: `millis()` and others are there twice.

## Why

A chip `#if` in an example is what a user and an assistant copy.

## Impact

`button` and `sleep` give the same bytes as before on the STM32, nRF52840, i.MX RT and NuMicro boards compared; `settings` grows by 4 to 12 bytes on two of three.
`tests/short_names` builds for the F411, the ESP32 and the M032, the same code runs on the host.

## Questions for the design session

- Should the rule move to `decisions.yaml` as a decision of its own?
