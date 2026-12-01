# 0019: Verino web server with WebSocket (verino_web.h)

- **Status:** applied-pending-review
- **Date:** 2026-12-01
- **Design version:** 0.4
- **Phase / task:** Phase C / web examples
- **Affects:** decisions D-050, D-051, D-052 (network, W5500, own MQTT client) in `docs/design/decisions.yaml`

## What the design says

vr::net gives Tcp, Udp and TcpServer on ESP32 (lwIP), STM32 + W5500 and native (D-050, D-051). For MQTT,
Verino has its own small header-only client over vr::net::Tcp so one API runs on every target, and ESP-IDF's
esp-mqtt stays usable on ESP32 (D-052). For web servers the design names nothing; `examples/net_server`
parses HTTP by hand.

## What we need instead

`verino_web.h` (opt-in, header-only, no heap, no task, Core rules): `vr::net::WebServer` over TcpServer with

- routes (method + exact path, function pointers, up to `VR_WEB_ROUTES`), `Request` (method, path, query,
  body) and `Response::send()`; one request per connection (`Connection: close`), head and body in one
  `VR_WEB_BUFFER` buffer; 400, 404, 405, 413, 500 and 503 answered by the server;
- WebSocket (RFC 6455) on a route made with `websocket()`: the accept key with its own SHA-1 and base64,
  `VR_WEB_SOCKETS` clients each in a fixed slot, whole text/binary messages up to `VR_WEB_WS_MESSAGE` to one
  handler, ping answered, close answered, `send()` / `broadcast()`;
- `poll()` never waits: up to `VR_WEB_HTTP` requests are read as their bytes arrive (a request in pieces is
  put together; one that is not complete within `VR_WEB_TIMEOUT_MS` is dropped), and the server pings each
  WebSocket client every `VR_WEB_PING_MS` and drops one silent for three of those; with every request
  buffer taken, a connection silent for `VR_WEB_IDLE_MS` (500) gives way to the next (as esp_http_server's
  `lru_purge_enable`). A browser's idle
  preconnect, a slow client or a phone that went away therefore cannot stop the pushes to the other pages.
  Measured in Simora (BlackPill + W5500 and ESP32-C3): with an idle connection, three reloading tabs or a
  WebSocket peer that stopped reading, the pushes kept their 1 s period (worst gap 1000 ms); the first
  version, which read a request to its end before going on, left a 2258 ms gap per idle connection.

The same rule as D-052: on ESP32, ESP-IDF's `esp_http_server` stays the choice for many connections, TLS or
file serving (`examples/web_server`).

## Why

A device page with live values is the common web use on these boards, and examples on the internet do it
with WebSocket: the page gets values pushed when they change instead of polling, and sends commands back on
the same connection. Doing it over vr::net keeps one app for ESP32 and STM32 + W5500 (esp_http_server is
ESP-only) and keeps memory fixed and visible: a W5500 has 8 sockets for everything, so the slot count is a
build-time number. SHA-1 is here (60 lines) rather than mbedTLS so the STM32 build needs no crypto library;
it only makes the handshake key, not security.

## Compressed pages (2026-12-01)

`WebServer::asset(path, type, gz, n)` serves bytes that are already gzip-compressed, with
`Content-Encoding: gzip` and `Vary: Accept-Encoding`; `Request::gzip` (from Accept-Encoding, q=0 respected)
and `Response::send_gzip()` let a handler do the same. A client that does not take gzip gets 406 rather
than bytes it cannot read; every browser asks for gzip. `tools/web_assets.py` turns a project's `web/`
folder into `include/web_assets.h` (gzip level 9, time 0: the same bytes every build), and `verino_pre.py`
runs it before each build of a project that has `web/`. Measured on `examples/web_dashboard`: the page is
2837 bytes, 1480 compressed; BlackPill flash 25068 -> 24176 B, RAM 4624 -> 4720 B (each of the
`VR_WEB_ROUTES` route slots carries the asset's type, pointer and length: 8 x 12 B).

## Impact

- New: `src/verino_web.h`, `tests/native/test/test_web` (SHA-1 and RFC 6455 vectors, HTTP routes and errors,
  WebSocket messages, ping, close and the slot limit), `examples/web_dashboard` (ESP32-C3 and BlackPill +
  W5500, Simora scenarios with a WebSocket step).
- Not breaking. No TLS (wss) and no fragmented messages: a fragmented or oversized message closes the
  connection with 1009.

## Questions for the design session

- Should `verino_web.h` get a decision of its own next to D-052?

## Placement (decided 2026-12-01)

`verino_web.h` stays in this repository as an opt-in Core header, next to `verino_net.h`, not in
verino-drivers or a library of its own:

- it keeps the Core rules (no heap, no exceptions, no `std::function`, fixed slots, every wait bounded), which
  the drivers repository does not demand; its native tests run with Core's (`tests/native/test/test_web`);
- it depends only on `vr::net` and changes with it (the W5500 listener fix of 2026-12-01 touched both), so one
  repository keeps them in step without a version matrix;
- nothing is linked unless an app includes it: the BlackPill weather build does not change.

A separate library would make sense if it grew past HTTP + WebSocket (TLS, file serving, a router with
patterns); for those, ESP-IDF's `esp_http_server` stays the answer on ESP32 (same rule as D-052).

