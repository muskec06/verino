// Verino web server with WebSocket (opt-in: #include <verino_web.h>). Apache-2.0.
//
// HTTP/1.1 and WebSocket (RFC 6455) over vr::net::TcpServer, so the same web app runs on ESP32 (Wi-Fi or the
// simulator's Ethernet), on STM32 with a W5500 and in the native build, as vr::net::Mqtt does (D-052; change
// note 0019). Header-only, no heap, no task: call poll() in the loop. poll() never waits for a client: a
// request is read as it arrives, across polls, so a connection that sends nothing (a browser's preconnect)
// or sends slowly holds only its own slot and the loop and the other clients go on.
//
// HTTP: VR_WEB_HTTP (2) requests at once, each in its own VR_WEB_BUFFER (1024) bytes for head and body; a
// larger request gets 413, one that is not complete after VR_WEB_TIMEOUT_MS (2000) is dropped; when every
// buffer is taken, a connection that has sent nothing for VR_WEB_IDLE_MS (500) gives way. One request
// per connection (the reply says Connection: close). Routes match the method and the exact path (the query
// string is apart); up to VR_WEB_ROUTES (8). No route: 404; the path with another method: 405. A handler
// answers with Response::send(); one that does not gives 500.
//
// Compressed pages: asset(path, type, gz, n) serves bytes already gzip-compressed (tools/web_assets.py makes
// them from a project's web/ folder at build time, so the page costs its compressed size in flash) with
// Content-Encoding: gzip. Every browser asks for gzip; a client that does not (curl without --compressed)
// gets 406. A handler can do the same with Request::gzip and Response::send_gzip().
//
// WebSocket: a route made with websocket() upgrades GET requests (Sec-WebSocket-Key; the accept key is SHA-1
// and base64, both here). Up to VR_WEB_SOCKETS (2) clients at once, each holding one TCP connection (a W5500
// has 8 sockets for everything: VR_WEB_SOCKETS + VR_WEB_HTTP + the listener). Another upgrade gets 503.
// Text and binary messages up to VR_WEB_WS_MESSAGE (256) bytes reach the handler whole; fragmented or larger
// ones close the connection (1009). Pings are answered; the server pings each client every VR_WEB_PING_MS
// (10000) and drops one that sent nothing (browsers answer pings by themselves) for 3 intervals, so a phone
// that left the network frees its slot instead of filling the send buffer. send() to one client,
// broadcast() to all; messages up to 65535 bytes.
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
#ifndef VR_WEB_HTTP
#define VR_WEB_HTTP 2            // requests read at once
#endif
#ifndef VR_WEB_IDLE_MS
#define VR_WEB_IDLE_MS 500       // with every request buffer taken, a connection silent this long gives way
#endif
#ifndef VR_WEB_TIMEOUT_MS
#define VR_WEB_TIMEOUT_MS 2000   // a request (or a WebSocket frame) not complete this long after it began is dropped
#endif
#ifndef VR_WEB_PING_MS
#define VR_WEB_PING_MS 10000     // the server pings WebSocket clients this often; 3 silent intervals drop one
#endif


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

// Accept-Encoding allows gzip: a "gzip" (or "*") entry whose q is not 0 (RFC 9110 12.5.3).
inline bool accepts_gzip(const char* v, size_t n) {
  for (size_t i = 0; i < n;) {
    size_t e = i;
    while (e < n && v[e] != ',') e++;
    size_t a = i, b = e;
    while (a < b && v[a] == ' ') a++;
    size_t name_end = a;
    while (name_end < b && v[name_end] != ';' && v[name_end] != ' ') name_end++;
    const size_t name_n = name_end - a;
    const bool name = (name_n == 4 && (v[a] | 0x20) == 'g' && (v[a + 1] | 0x20) == 'z' && (v[a + 2] | 0x20) == 'i' &&
                       (v[a + 3] | 0x20) == 'p') || (name_n == 1 && v[a] == '*');
    if (name) {
      bool zero = false;   // ";q=0", ";q=0.0", ";q=0.000"
      for (size_t k = name_end; k + 2 < b; k++)
        if ((v[k] | 0x20) == 'q' && v[k + 1] == '=') {
          zero = v[k + 2] == '0';
          for (size_t d = k + 3; zero && d < b && v[d] != ' '; d++) zero = v[d] == '0' || v[d] == '.';
        }
      if (!zero) return true;
    }
    i = e + 1;
  }
  return false;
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
  bool gzip = false;         // the client takes gzip-compressed answers (Accept-Encoding)
};

class Response {
 public:
  explicit Response(Tcp& c) : c_(c) {}
  // Sends the whole reply (status line, Content-Type, Content-Length, Connection: close, body).
  void send(int status, const char* type, const void* body, size_t n) { reply(status, type, body, n, ""); }
  // body is gzip-compressed bytes (send only when Request::gzip is true).
  void send_gzip(int status, const char* type, const void* gz, size_t n) {
    reply(status, type, gz, n, "Content-Encoding: gzip\r\nVary: Accept-Encoding\r\n");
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
      case 406: return "Not Acceptable";
      case 413: return "Content Too Large";
      case 500: return "Internal Server Error";
      case 503: return "Service Unavailable";
      default: return "";
    }
  }

 private:
  void reply(int status, const char* type, const void* body, size_t n, const char* extra) {
    char head[208];
    format(head, sizeof(head), "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n%sConnection: close\r\n\r\n",
           status, reason(status), type, unsigned(n), extra);
    c_.write(head);
    if (n) c_.write(body, n);
    sent_ = true;
  }
  Tcp& c_;
  bool sent_ = false;
};

class WebServer {
 public:
  using Handler = void (*)(const Request& req, Response& res);
  using WsHandler = void (*)(int client, const char* data, size_t n);   // client: a slot number
  using WsEvent = void (*)(int client, bool connected);

  // A route: method ("GET", "POST", ...) and exact path. Err::Busy when VR_WEB_ROUTES are taken.
  Err on(const char* method, const char* path, Handler h) {
    if (n_routes_ == VR_WEB_ROUTES) return Err::Busy;
    routes_[n_routes_++] = {method, path, h, nullptr};
    return Err::Ok;
  }
  // A GET route that answers fixed gzip-compressed bytes (tools/web_assets.py); 406 to a client without gzip.
  Err asset(const char* path, const char* type, const void* gz, size_t n) {
    if (n_routes_ == VR_WEB_ROUTES) return Err::Busy;
    routes_[n_routes_++] = {"GET", path, nullptr, nullptr, type, gz, n};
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

  // One step for every connection, no waiting: WebSocket frames that arrived, requests read as far as they
  // came (answered when whole), pings due, a waiting connection taken.
  void poll() {
    const uint32_t now = millis();
    for (int i = 0; i < kSlots; i++) {
      if (slot_[i].ws) {
        ws_poll(i, now);
      } else if (slot_[i].buf >= 0) {
        http_step(i, now);
      }
    }
    int free_slot = -1, free_buf = -1;
    for (int i = 0; i < kSlots && free_slot < 0; i++)
      if (!slot_[i].ws && slot_[i].buf < 0) free_slot = i;
    for (int b = 0; b < VR_WEB_HTTP && free_buf < 0; b++)
      if (!buf_used_[b]) free_buf = b;
    if (free_buf < 0 && free_slot >= 0) {   // every buffer taken: a silent connection (a browser's preconnect,
      int idle = -1;                        // which it reopens when it needs one) gives way to the next
      for (int i = 0; i < kSlots; i++)
        if (!slot_[i].ws && slot_[i].buf >= 0 && slot_[i].n == 0 && now - slot_[i].t0 > VR_WEB_IDLE_MS &&
            (idle < 0 || slot_[i].t0 - slot_[idle].t0 > 0x80000000u)) idle = i;
      if (idle >= 0) {
        free_buf = slot_[idle].buf;
        end_http(idle);
      }
    }
    if (free_slot < 0 || free_buf < 0) return;   // the next connection waits in the listener
    if (server_.accept(slot_[free_slot].tcp) != Err::Ok) return;
    slot_[free_slot].buf = int8_t(free_buf);
    slot_[free_slot].n = 0;
    slot_[free_slot].t0 = now;
    buf_used_[free_buf] = true;
    requests_++;
    http_step(free_slot, now);   // the request is often there already
  }

  // A message to one WebSocket client: Err::Ok; Err::Invalid when it is not open or the connection broke
  // (it is then closed).
  Err send(int client, const char* text) { return send(client, text, strlen(text), 0x1); }
  Err send(int client, const void* data, size_t n, uint8_t opcode = 0x2) {
    if (client < 0 || client >= kSlots || !slot_[client].ws || n > 0xFFFF) return Err::Invalid;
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
    Tcp& c = slot_[client].tcp;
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
      if (slot_[i].ws && send(i, text) == Err::Ok) k++;
    return k;
  }
  int clients() const {
    int k = 0;
    for (const Slot& s : slot_) k += s.ws != nullptr;
    return k;
  }
  unsigned requests() const { return requests_; }

 private:
  static constexpr int kSlots = VR_WEB_SOCKETS + VR_WEB_HTTP;
  struct Route {
    const char* method;
    const char* path;
    Handler handler;
    WsHandler ws;
    const char* type = nullptr;   // asset(): Content-Type and the gzip bytes
    const void* gz = nullptr;
    size_t gz_len = 0;
  };
  struct Slot {
    Tcp tcp;
    const Route* ws = nullptr;   // an open WebSocket client
    int8_t buf = -1;             // reading a request into req_buf_[buf]
    uint16_t n = 0;              // bytes of it so far
    uint32_t t0 = 0;             // when it began (HTTP) / last frame from the client (WebSocket)
    uint32_t pinged = 0;         // last ping sent (WebSocket)
  };

  void end_http(int i) {
    Slot& s = slot_[i];
    buf_used_[s.buf] = false;
    s.buf = -1;
    if (!s.ws) s.tcp.close();
  }

  void reply_close(int i, int status, const char* text) {
    Response(slot_[i].tcp).send(status, "text/plain", text);
    end_http(i);
  }

  // Reads what arrived of slot i's request; parses and answers it once head and body are whole.
  void http_step(int i, uint32_t now) {
    Slot& s = slot_[i];
    Tcp& c = s.tcp;
    char* buf = req_buf_[s.buf];
    for (size_t avail; (avail = c.available()) > 0;) {
      const size_t room = sizeof(req_buf_[0]) - 1 - s.n;
      if (room == 0) return reply_close(i, 413, "request too large\n");
      const size_t r = c.read(buf + s.n, avail < room ? avail : room, 0);
      if (r == 0) break;
      s.n = uint16_t(s.n + r);
    }
    buf[s.n] = 0;
    char* end = s.n >= 4 ? strstr(buf, "\r\n\r\n") : nullptr;
    if (!end || !body_complete(buf, end, s.n)) {
      if (now - s.t0 > VR_WEB_TIMEOUT_MS || (!c.connected() && !c.available())) end_http(i);   // gave up or left
      return;
    }
    handle(i, buf, end);
  }

  // Content-Length bytes after the head are in (or there is no body); a body that cannot fit is "whole"
  // so handle() answers 413.
  bool body_complete(char* buf, char* end, size_t n) {
    const size_t len = content_length(buf, end);
    const size_t head = size_t(end + 4 - buf);
    return head + len >= sizeof(req_buf_[0]) || n >= head + len;
  }

  static size_t content_length(const char* buf, const char* end) {
    for (const char* h = strstr(buf, "\r\n"); h && h < end; h = strstr(h + 2, "\r\n")) {
      const char* k = h + 2;
      const char* colon = static_cast<const char*>(memchr(k, ':', size_t(end - k)));
      const char* e = strstr(k, "\r\n");
      if (!colon || (e && colon > e)) continue;
      if (web_detail::iequal(k, size_t(colon - k), "content-length")) {   // digits only (no strtoul)
        size_t v = 0;
        for (const char* d = colon + 1; *d == ' ' || (*d >= '0' && *d <= '9'); d++)
          if (*d != ' ' && v < 0xFFFF) v = v * 10 + size_t(*d - '0');
        return v;
      }
    }
    return 0;
  }

  void handle(int i, char* buf, char* end) {
    Request req;
    const size_t len = content_length(buf, end);   // before the request line is cut into strings
    char* line_end = strstr(buf, "\r\n");
    *line_end = 0;
    char* sp1 = strchr(buf, ' ');
    char* sp2 = sp1 ? strchr(sp1 + 1, ' ') : nullptr;
    if (!sp1 || !sp2) return reply_close(i, 400, "bad request line\n");
    *sp1 = *sp2 = 0;
    req.method = buf;
    req.path = sp1 + 1;
    if (char* q = strchr(sp1 + 1, '?')) {
      *q = 0;
      req.query = q + 1;
    }
    const char* ws_key = nullptr;
    size_t ws_key_len = 0;
    bool upgrade = false;
    for (char* h = line_end + 2; h < end;) {   // the headers that matter here
      char* e = strstr(h, "\r\n");
      char* colon = static_cast<char*>(memchr(h, ':', size_t(e - h)));
      if (colon) {
        const size_t kn = size_t(colon - h);
        char* v = colon + 1;
        while (*v == ' ') v++;
        const size_t vn = size_t(e - v);
        if (web_detail::iequal(h, kn, "upgrade")) upgrade = web_detail::iequal(v, vn, "websocket");
        if (web_detail::iequal(h, kn, "accept-encoding")) req.gzip = web_detail::accepts_gzip(v, vn);
        if (web_detail::iequal(h, kn, "sec-websocket-key")) {
          ws_key = v;
          ws_key_len = vn;
        }
      }
      h = e + 2;
    }
    char* body = end + 4;
    if (size_t(body - buf) + len >= sizeof(req_buf_[0])) return reply_close(i, 413, "request too large\n");
    body[len] = 0;
    req.body = body;
    req.body_len = len;

    const Route* match = nullptr;
    bool path_known = false;
    for (int k = 0; k < n_routes_ && !match; k++) {
      if (strcmp(routes_[k].path, req.path) != 0) continue;
      path_known = true;
      if (strcmp(routes_[k].method, req.method) == 0) match = &routes_[k];
    }
    if (!match) return reply_close(i, path_known ? 405 : 404, path_known ? "method not allowed\n" : "not found\n");
    if (match->ws) {
      if (!upgrade || !ws_key) return reply_close(i, 400, "WebSocket upgrade expected\n");
      if (clients() >= VR_WEB_SOCKETS) return reply_close(i, 503, "too many WebSocket clients\n");
      char accept[29];
      web_detail::ws_accept(ws_key, ws_key_len, accept);
      char reply[160];
      format(reply, sizeof(reply),
             "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
             "Sec-WebSocket-Accept: %s\r\n\r\n", accept);
      Slot& s = slot_[i];
      s.tcp.write(reply);
      s.ws = match;   // this connection is now the client in this slot
      end_http(i);    // frees the request buffer, keeps the connection
      s.t0 = s.pinged = millis();
      if (on_event_) on_event_(i, true);
      return;
    }
    Response res(slot_[i].tcp);
    if (match->gz) {
      if (!req.gzip) return reply_close(i, 406, "this page is gzip-compressed: open it in a browser (curl --compressed)\n");
      res.send_gzip(200, match->type, match->gz, match->gz_len);
    } else {
      match->handler(req, res);
    }
    if (!res.sent()) res.send(500, "text/plain", "no reply\n");
    end_http(i);
  }

  // Exactly n bytes of a frame whose start arrived; false when the rest does not come in time.
  bool read_all(Tcp& c, uint8_t* p, size_t n) {
    const uint32_t t0 = millis();
    for (size_t got = 0; got < n;) {
      const size_t r = c.read(p + got, n - got, 20);
      if (r == 0 && (!c.connected() || millis() - t0 > VR_WEB_TIMEOUT_MS)) return false;
      got += r;
    }
    return true;
  }

  // One waiting frame of client i, if any (client frames are masked, RFC 6455 section 5.3); keepalive.
  void ws_poll(int i, uint32_t now) {
    Slot& s = slot_[i];
    Tcp& c = s.tcp;
    if (c.available() < 2) {
      if (!c.connected() || now - s.t0 > 3u * VR_WEB_PING_MS) return drop(i);   // gone, or silent too long
      if (now - s.pinged >= VR_WEB_PING_MS) {
        s.pinged = now;
        send(i, "", 0, 0x9);
      }
      return;
    }
    uint8_t h[2];
    if (!read_all(c, h, 2)) return drop(i);
    s.t0 = now;   // the client is there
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
    uint8_t* p = reinterpret_cast<uint8_t*>(ws_buf_);
    if (!read_all(c, p, size_t(len))) return drop(i);
    for (size_t j = 0; j < len; j++) p[j] ^= mask[j & 3];
    p[len] = 0;
    switch (opcode) {
      case 0x1:
      case 0x2:
        if (s.ws->ws) s.ws->ws(i, ws_buf_, size_t(len));
        break;
      case 0x8:   // close: answer it, then the connection goes
        return close_ws(i, 1000);
      case 0x9:   // ping: pong with the same data
        send(i, p, size_t(len), 0xA);
        break;
      default:    // pong and reserved opcodes: the client is alive, nothing else
        break;
    }
  }

  void close_ws(int i, uint16_t code) {
    const uint8_t frame[4] = {0x88, 2, uint8_t(code >> 8), uint8_t(code)};
    slot_[i].tcp.write(frame, sizeof(frame));
    drop(i);
  }

  void drop(int i) {
    Slot& s = slot_[i];
    s.tcp.close();
    if (s.ws) {
      s.ws = nullptr;
      if (on_event_) on_event_(i, false);
    }
  }

  TcpServer server_;
  Route routes_[VR_WEB_ROUTES] = {};
  int n_routes_ = 0;
  WsEvent on_event_ = nullptr;
  Slot slot_[kSlots];
  bool buf_used_[VR_WEB_HTTP] = {};
  unsigned requests_ = 0;
  char req_buf_[VR_WEB_HTTP][VR_WEB_BUFFER];
  char ws_buf_[VR_WEB_WS_MESSAGE + 1];
};

}  // namespace verino::net
