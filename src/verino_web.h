// Verino web server with WebSocket (opt-in: #include <verino_web.h>). Apache-2.0.
//
// HTTP/1.1 and WebSocket (RFC 6455) over vr::net::TcpServer, so the same web app runs on ESP32 (Wi-Fi or the
// simulator's Ethernet), on STM32 with a W5500 and in the native build, as vr::net::Mqtt does (D-052; change
// note 0019). Header-only, no heap, no task: call poll() in the loop.
//
// HTTP: one request per connection (the reply says Connection: close). The request head and body go into one
// buffer of VR_WEB_BUFFER bytes (default 1024); a larger request gets 413. Routes match the method and the
// exact path (the query string is apart); up to VR_WEB_ROUTES (8). No route: 404; the path with another
// method: 405. A handler answers with Response::send(); one that does not gives 500.
//
// WebSocket: a route made with websocket() upgrades GET requests (Sec-WebSocket-Key; the accept key is SHA-1
// and base64, both here). Up to VR_WEB_SOCKETS (2) clients at once, each holding one TCP connection (a W5500
// has 8 sockets for everything). Text and binary messages up to VR_WEB_WS_MESSAGE bytes (default 256) reach
// the handler whole; fragmented or larger ones close the connection (1009). Pings are answered. The server
// sends unmasked frames: send() to one client, broadcast() to all.
//
//   vr::net::WebServer web;
//   web.on("GET", "/", [](const vr::net::Request&, vr::net::Response& r) { r.send(200, "text/html", kPage); });
//   web.websocket("/ws", [](int client, const char* text, size_t n) { ... });
//   web.begin(80);
//   for (;;) { web.poll(); if (every) web.broadcast("{\"t\":1}"); }
#pragma once
#include <cstring>

#include "verino_net.h"

#ifndef VR_WEB_BUFFER
#define VR_WEB_BUFFER 1024
#endif
#ifndef VR_WEB_ROUTES
#define VR_WEB_ROUTES 8
#endif
#ifndef VR_WEB_SOCKETS
#define VR_WEB_SOCKETS 2
#endif
#ifndef VR_WEB_WS_MESSAGE
#define VR_WEB_WS_MESSAGE 256
#endif
#ifndef VR_WEB_TIMEOUT_MS
#define VR_WEB_TIMEOUT_MS 2000   // a request head or a frame that stalls this long drops the connection
#endif

static_assert(VR_WEB_WS_MESSAGE < VR_WEB_BUFFER, "a WebSocket message is read into the request buffer");

namespace verino::net {

namespace web_detail {

// SHA-1 (FIPS 180-4) for the WebSocket accept key only.
inline void sha1(const uint8_t* data, size_t n, uint8_t out[20]) {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  auto rol = [](uint32_t x, int s) { return (x << s) | (x >> (32 - s)); };
  const uint64_t bits = uint64_t(n) * 8;
  const size_t total = ((n + 8) / 64 + 1) * 64;
  for (size_t off = 0; off < total; off += 64) {
    uint8_t blk[64];
    for (size_t i = 0; i < 64; i++) {
      const size_t k = off + i;
      blk[i] = k < n ? data[k] : k == n ? 0x80 : k >= total - 8 ? uint8_t(bits >> (8 * (total - 1 - k))) : 0;
    }
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
      w[i] = uint32_t(blk[4 * i]) << 24 | uint32_t(blk[4 * i + 1]) << 16 | uint32_t(blk[4 * i + 2]) << 8 | blk[4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
      const uint32_t k = i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u;
      const uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rol(b, 30);
      b = a;
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }
  for (int i = 0; i < 20; i++) out[i] = uint8_t(h[i / 4] >> (24 - 8 * (i % 4)));
}

// base64 of n bytes into out (4 * ceil(n / 3) + 1 bytes); returns the length.
inline size_t base64(const uint8_t* in, size_t n, char* out) {
  static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t v = uint32_t(in[i]) << 16 | (i + 1 < n ? uint32_t(in[i + 1]) << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = k[v >> 18 & 63];
    out[o++] = k[v >> 12 & 63];
    out[o++] = i + 1 < n ? k[v >> 6 & 63] : '=';
    out[o++] = i + 2 < n ? k[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}

// Sec-WebSocket-Accept for a Sec-WebSocket-Key (RFC 6455 section 4.2.2); out holds 29 bytes.
inline void ws_accept(const char* key, size_t key_len, char out[29]) {
  static const char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  uint8_t buf[64 + sizeof(guid)];
  if (key_len > 64) key_len = 64;
  memcpy(buf, key, key_len);
  memcpy(buf + key_len, guid, sizeof(guid) - 1);
  uint8_t digest[20];
  sha1(buf, key_len + sizeof(guid) - 1, digest);
  base64(digest, 20, out);
}

inline bool iequal(const char* a, size_t n, const char* b) {
  if (strlen(b) != n) return false;
  for (size_t i = 0; i < n; i++)
    if ((a[i] | 0x20) != (b[i] | 0x20)) return false;
  return true;
}

}  // namespace web_detail

struct Request {
  const char* method = "";   // "GET", "POST", ...
  const char* path = "";     // without the query string
  const char* query = "";    // after '?', "" when none
  const char* body = "";     // Content-Length bytes, NUL-terminated
  size_t body_len = 0;
};

class Response {
 public:
  explicit Response(Tcp& c) : c_(c) {}
  // Sends the whole reply (status line, Content-Type, Content-Length, Connection: close, body).
  void send(int status, const char* type, const void* body, size_t n) {
    char head[160];
    format(head, sizeof(head), "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
           status, reason(status), type, unsigned(n));
    c_.write(head);
    if (n) c_.write(body, n);
    sent_ = true;
  }
  void send(int status, const char* type, const char* text) { send(status, type, text, strlen(text)); }
  bool sent() const { return sent_; }

  static const char* reason(int s) {
    switch (s) {
      case 101: return "Switching Protocols";
      case 200: return "OK";
      case 201: return "Created";
      case 204: return "No Content";
      case 400: return "Bad Request";
      case 404: return "Not Found";
      case 405: return "Method Not Allowed";
      case 413: return "Content Too Large";
      case 500: return "Internal Server Error";
      case 503: return "Service Unavailable";
      default: return "";
    }
  }

 private:
  Tcp& c_;
  bool sent_ = false;
};

class WebServer {
 public:
  using Handler = void (*)(const Request& req, Response& res);
  using WsHandler = void (*)(int client, const char* data, size_t n);   // client: a slot, 0 .. VR_WEB_SOCKETS
  using WsEvent = void (*)(int client, bool connected);

  // A route: method ("GET", "POST", ...) and exact path. Err::Busy when VR_WEB_ROUTES are taken.
  Err on(const char* method, const char* path, Handler h) {
    if (n_routes_ == VR_WEB_ROUTES) return Err::Busy;
    routes_[n_routes_++] = {method, path, h, nullptr};
    return Err::Ok;
  }
  // A WebSocket endpoint: a GET to path upgrades; each message goes to on_message, opens and closes to
  // on_event.
  Err websocket(const char* path, WsHandler on_message, WsEvent on_event = nullptr) {
    if (n_routes_ == VR_WEB_ROUTES) return Err::Busy;
    routes_[n_routes_++] = {"GET", path, nullptr, on_message};
    on_event_ = on_event;
    return Err::Ok;
  }
  Err begin(uint16_t port = 80) { return server_.begin(port); }

  // Serves every WebSocket client's waiting frames and one waiting HTTP request, if any.
  void poll() {
    for (int i = 0; i < kSlots; i++)
      if (ws_[i]) ws_poll(i);
    for (int i = 0; i < kSlots; i++) {   // the first free connection takes the next request
      if (ws_[i]) continue;
      if (server_.accept(pool_[i]) == Err::Ok) serve(i);
      return;
    }
  }

  // A message to one WebSocket client: Err::Ok; Err::Invalid when it is not open or the connection broke
  // (it is then closed).
  Err send(int client, const char* text) { return send(client, text, strlen(text), 0x1); }
  Err send(int client, const void* data, size_t n, uint8_t opcode = 0x2) {
    if (client < 0 || client >= kSlots || !ws_[client] || n > 0xFFFF) return Err::Invalid;
    uint8_t h[4] = {uint8_t(0x80 | opcode), 0, 0, 0};
    size_t hn = 2;
    if (n < 126) {
      h[1] = uint8_t(n);
    } else {
      h[1] = 126;
      h[2] = uint8_t(n >> 8);
      h[3] = uint8_t(n);
      hn = 4;
    }
    Tcp& c = pool_[client];
    if (c.write(h, hn) != hn || (n && c.write(data, n) != n)) {
      drop(client);
      return Err::Invalid;
    }
    return Err::Ok;
  }
  // A text message to every WebSocket client; returns how many got it.
  int broadcast(const char* text) {
    int k = 0;
    for (int i = 0; i < kSlots; i++)
      if (ws_[i] && send(i, text) == Err::Ok) k++;
    return k;
  }
  int clients() const {
    int k = 0;
    for (const Route* w : ws_) k += w != nullptr;
    return k;
  }
  unsigned requests() const { return requests_; }

 private:
  static constexpr int kSlots = VR_WEB_SOCKETS + 1;   // WebSocket clients, and one more for HTTP
  struct Route {
    const char* method;
    const char* path;
    Handler handler;
    WsHandler ws;
  };

  // Reads the head (and body) into buf_, parses it, answers or upgrades.
  void serve(int slot) {
    Tcp& c = pool_[slot];
    requests_++;
    size_t n = 0;
    const uint32_t t0 = millis();
    char* end = nullptr;
    while (!(end = find_head_end(n))) {
      if (n == sizeof(buf_) - 1) return reply_close(c, 413, "request too large\n");
      const size_t r = c.read(buf_ + n, sizeof(buf_) - 1 - n, 50);
      if (r == 0 && (!c.connected() || millis() - t0 > VR_WEB_TIMEOUT_MS)) return c.close();
      n += r;
    }
    Request req;
    char* line_end = strstr(buf_, "\r\n");
    *line_end = 0;
    char* sp1 = strchr(buf_, ' ');
    char* sp2 = sp1 ? strchr(sp1 + 1, ' ') : nullptr;
    if (!sp1 || !sp2) return reply_close(c, 400, "bad request line\n");
    *sp1 = *sp2 = 0;
    req.method = buf_;
    req.path = sp1 + 1;
    if (char* q = strchr(sp1 + 1, '?')) {
      *q = 0;
      req.query = q + 1;
    }
    size_t content_len = 0;
    const char* ws_key = nullptr;
    size_t ws_key_len = 0;
    bool upgrade = false;
    for (char* h = line_end + 2; h < end;) {   // headers: the three that matter here
      char* e = strstr(h, "\r\n");
      char* colon = static_cast<char*>(memchr(h, ':', size_t(e - h)));
      if (colon) {
        const size_t kn = size_t(colon - h);
        char* v = colon + 1;
        while (*v == ' ') v++;
        const size_t vn = size_t(e - v);
        if (web_detail::iequal(h, kn, "content-length")) {   // digits only (no strtoul: newlib's reentrancy)
          content_len = 0;
          for (const char* d = v; d < e && *d >= '0' && *d <= '9' && content_len < sizeof(buf_); d++)
            content_len = content_len * 10 + size_t(*d - '0');
        }
        if (web_detail::iequal(h, kn, "upgrade")) upgrade = web_detail::iequal(v, vn, "websocket");
        if (web_detail::iequal(h, kn, "sec-websocket-key")) {
          ws_key = v;
          ws_key_len = vn;
        }
      }
      h = e + 2;
    }
    char* body = end + 4;
    const size_t head = size_t(body - buf_);
    if (head + content_len >= sizeof(buf_)) return reply_close(c, 413, "request too large\n");
    size_t have = n - head;
    while (have < content_len) {
      const size_t r = c.read(body + have, content_len - have, 50);
      if (r == 0 && (!c.connected() || millis() - t0 > VR_WEB_TIMEOUT_MS)) return c.close();
      have += r;
    }
    body[content_len] = 0;
    req.body = body;
    req.body_len = content_len;

    const Route* match = nullptr;
    bool path_known = false;
    for (int i = 0; i < n_routes_ && !match; i++) {
      if (strcmp(routes_[i].path, req.path) != 0) continue;
      path_known = true;
      if (strcmp(routes_[i].method, req.method) == 0) match = &routes_[i];
    }
    if (!match) return reply_close(c, path_known ? 405 : 404, path_known ? "method not allowed\n" : "not found\n");
    if (match->ws) {
      if (!upgrade || !ws_key) return reply_close(c, 400, "WebSocket upgrade expected\n");
      if (clients() == VR_WEB_SOCKETS) return reply_close(c, 503, "too many WebSocket clients\n");
      char accept[29];
      web_detail::ws_accept(ws_key, ws_key_len, accept);
      char reply[160];
      format(reply, sizeof(reply),
             "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
             "Sec-WebSocket-Accept: %s\r\n\r\n", accept);
      c.write(reply);
      ws_[slot] = match;   // this connection is now the client in this slot
      if (on_event_) on_event_(slot, true);
      return;
    }
    Response res(c);
    match->handler(req, res);
    if (!res.sent()) res.send(500, "text/plain", "no reply\n");
    c.close();
  }

  char* find_head_end(size_t n) {
    buf_[n] = 0;
    return n >= 4 ? strstr(buf_, "\r\n\r\n") : nullptr;
  }

  void reply_close(Tcp& c, int status, const char* text) {
    Response(c).send(status, "text/plain", text);
    c.close();
  }

  // Exactly n bytes, or false when the connection stalls VR_WEB_TIMEOUT_MS or closes.
  bool read_all(Tcp& c, uint8_t* p, size_t n) {
    const uint32_t t0 = millis();
    for (size_t got = 0; got < n;) {
      const size_t r = c.read(p + got, n - got, 50);
      if (r == 0 && (!c.connected() || millis() - t0 > VR_WEB_TIMEOUT_MS)) return false;
      got += r;
    }
    return true;
  }

  // One waiting frame of client i, if any (client frames are masked, RFC 6455 section 5.3).
  void ws_poll(int i) {
    Tcp& c = pool_[i];
    if (!c.connected()) return drop(i);
    if (c.available() < 2) return;
    uint8_t h[2];
    if (!read_all(c, h, 2)) return drop(i);
    const uint8_t opcode = h[0] & 0x0F;
    uint64_t len = h[1] & 0x7F;
    if (len >= 126) {
      uint8_t ext[8];
      const size_t k = len == 126 ? 2 : 8;
      if (!read_all(c, ext, k)) return drop(i);
      len = 0;
      for (size_t j = 0; j < k; j++) len = len << 8 | ext[j];
    }
    uint8_t mask[4] = {0, 0, 0, 0};
    if ((h[1] & 0x80) && !read_all(c, mask, 4)) return drop(i);
    const bool fin = h[0] & 0x80;
    if (!fin || opcode == 0x0 || len > VR_WEB_WS_MESSAGE) return close_ws(i, 1009);   // not handled here
    uint8_t* p = reinterpret_cast<uint8_t*>(buf_);
    if (!read_all(c, p, size_t(len))) return drop(i);
    for (size_t j = 0; j < len; j++) p[j] ^= mask[j & 3];
    p[len] = 0;
    switch (opcode) {
      case 0x1:
      case 0x2:
        if (ws_[i] && ws_[i]->ws) ws_[i]->ws(i, buf_, size_t(len));
        break;
      case 0x8:   // close: answer it, then the connection goes
        return close_ws(i, 1000);
      case 0x9:   // ping: pong with the same data
        send(i, p, size_t(len), 0xA);
        break;
      default:    // pong and reserved opcodes: nothing to do
        break;
    }
  }

  void close_ws(int i, uint16_t code) {
    const uint8_t frame[4] = {0x88, 2, uint8_t(code >> 8), uint8_t(code)};
    pool_[i].write(frame, sizeof(frame));
    drop(i);
  }

  void drop(int i) {
    pool_[i].close();
    if (ws_[i]) {
      ws_[i] = nullptr;
      if (on_event_) on_event_(i, false);
    }
  }

  TcpServer server_;
  Route routes_[VR_WEB_ROUTES] = {};
  int n_routes_ = 0;
  WsEvent on_event_ = nullptr;
  Tcp pool_[kSlots];
  const Route* ws_[kSlots] = {};   // the WebSocket route of a slot's open client, nullptr: free or HTTP
  unsigned requests_ = 0;
  char buf_[VR_WEB_BUFFER];
};

}  // namespace verino::net
