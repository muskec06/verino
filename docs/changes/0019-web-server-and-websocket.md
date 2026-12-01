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
  `VR_WEB_SOCKETS` clients each in a fixed slot (+1 slot for HTTP), whole text/binary messages up to
  `VR_WEB_WS_MESSAGE` to one handler, ping answered, close answered, `send()` / `broadcast()`.

The same rule as D-052: on ESP32, ESP-IDF's `esp_http_server` stays the choice for many connections, TLS or
file serving (`examples/web_server`).

## Why

A device page with live values is the common web use on these boards, and examples on the internet do it
with WebSocket: the page gets values pushed when they change instead of polling, and sends commands back on
the same connection. Doing it over vr::net keeps one app for ESP32 and STM32 + W5500 (esp_http_server is
ESP-only) and keeps memory fixed and visible: a W5500 has 8 sockets for everything, so the slot count is a
build-time number. SHA-1 is here (60 lines) rather than mbedTLS so the STM32 build needs no crypto library;
it only makes the handshake key, not security.

## Impact

- New: `src/verino_web.h`, `tests/native/test/test_web` (SHA-1 and RFC 6455 vectors, HTTP routes and errors,
  WebSocket messages, ping, close and the slot limit), `examples/web_dashboard` (ESP32-C3 and BlackPill +
  W5500, Simora scenarios with a WebSocket step).
- Not breaking. No TLS (wss) and no fragmented messages: a fragmented or oversized message closes the
  connection with 1009.

## Questions for the design session

- Should `verino_web.h` get a decision of its own next to D-052?
