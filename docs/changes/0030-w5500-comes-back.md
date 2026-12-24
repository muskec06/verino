# 0030: a W5500 that lost its cable, its wires or its power comes back

- **Status:** applied-pending-review
- **Date:** 2026-12-24
- **Design version:** 0.4
- **Phase / task:** Simora 17/03b (every example against every failure)
- **Affects:** verino_net.h with a W5500 (ESP32 family, stand-alone STM32); the network examples

## What the design says

`vr::net::begin(W5500)` waits up to 15 s for an address and returns an error; the examples stop for good (`vr::log::fatal`) on any error.

## What we need instead

- `begin()` returns `Err::Invalid` only when no W5500 answers, and may be called again then. `Err::Timeout` means that the chip is there and the
  address is not: the network goes on trying and `vr::net::up()` tells when it is there.
- The chip is checked while it works. When its settings are gone (power lost, wires loose) it is set up again as soon as it answers; the sockets
  and the DHCP lease start over. ESP32 family: a timer reads one register every 500 ms. STM32: `poll()` reads one, also behind `up()`.
- STM32: DHCP is asked again every 10 s when there was no answer at `begin()`.
- The examples ask for the W5500 every 2 s in place of stopping, and start their server when the network is up.

## Why

A device in a cabinet starts together with its switch, often before it, and nobody presses reset. Before, a cable plugged in after 15 s was
found by the ESP32 family only, and a W5500 that lost its power for a moment left the app without a network until the next restart.

## Impact

One register read more per 500 ms (ESP32 family) or per `poll()` interval (STM32). Open connections end when the chip restarts; `Mqtt` connects
again by the app's usual retry. Checked in Simora: `examples/net_mqtt/sim/scenario-*-cable.yaml` with failing twins on a BlackPill and an
ESP32-C3, and `simora stress` on both and an ESP32-C6. Not checked on a real W5500: its registers after a power loss are the datasheet's
reset values in the model.
