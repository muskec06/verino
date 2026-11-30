# 0015: vr::net::TcpServer (a server on the device)

- **Status:** applied-pending-review
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Simora S3-04e (connectivity per chip: an HTTP server on the device)
- **Affects:** design "Network" (D-051: vr::net::Tcp and Udp on every target)

## What the design says

D-051: one TCP client (`Tcp`) and `Udp` on every target (BSD sockets on ESP32 and native, the W5500's hardware
sockets on STM32). Nothing listens.

## What we need instead

`vr::net::TcpServer`: `begin(port)`, `accept(Tcp& client, timeout_ms = 0)` polled from the loop (no callback, no
task, no heap), `close()`. BSD sockets: a non-blocking listening socket (backlog 2). W5500: one hardware socket
in LISTEN (Sn_CR 02h, Sn_SR 14h); when it is ESTABLISHED it becomes the client's socket and the next free socket
listens (all 8 busy: tried again at the next accept()). `Tcp` gains `friend class TcpServer`.

## Why

A web page or a REST endpoint on the device is one of the most common IoT tasks; without it users had to drop to
lwIP or the W5500 registers and lose the same-code-everywhere promise.

## Impact

New example `examples/net_server` (GET /status, POST /led, 404), Simora scenarios with twins on ESP32, ESP32-C3,
ESP32-S3 (QEMU hostfwd) and a BlackPill with a W5500 (Simora's W5500 model now takes requests into a LISTEN
socket). Native test `test_tcp_server_accepts_and_answers`. Skill text updated. No change to existing APIs.
