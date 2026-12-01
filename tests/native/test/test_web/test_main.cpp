// vr::net::WebServer on the native backend: SHA-1 and the WebSocket accept key against published vectors,
// then HTTP and WebSocket against a raw-socket client thread on 127.0.0.1 while the test thread polls.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#define VR_WEB_PING_MS 200   // keepalive tests in under a second
#include <verino_web.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

namespace {

constexpr uint16_t kPort = 18089;

std::string hex(const uint8_t* d, size_t n) {
  static const char k[] = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) {
    s += k[d[i] >> 4];
    s += k[d[i] & 15];
  }
  return s;
}

std::string sha1_hex(const std::string& in) {
  uint8_t out[20];
  vr::net::web_detail::sha1(reinterpret_cast<const uint8_t*>(in.data()), in.size(), out);
  return hex(out, 20);
}

int dial() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_port = htons(kPort);
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) != 0) {
    close(fd);
    return -1;
  }
  timeval tv{3, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  return fd;
}

std::string read_to_close(int fd) {
  std::string s;
  char b[512];
  for (ssize_t r; (r = recv(fd, b, sizeof(b), 0)) > 0;) s.append(b, size_t(r));
  return s;
}

std::string read_head(int fd) {   // up to and with the blank line
  std::string s;
  char ch;
  while (s.find("\r\n\r\n") == std::string::npos && recv(fd, &ch, 1, 0) == 1) s += ch;
  return s;
}

// A client frame: FIN, opcode, masked with a fixed key.
std::string client_frame(uint8_t opcode, const std::string& payload) {
  const uint8_t key[4] = {0x11, 0x22, 0x33, 0x44};
  std::string f;
  f += char(0x80 | opcode);
  f += char(0x80 | payload.size());   // tests keep payloads under 126 bytes
  f.append(reinterpret_cast<const char*>(key), 4);
  for (size_t i = 0; i < payload.size(); i++) f += char(payload[i] ^ key[i & 3]);
  return f;
}

// A server frame: returns opcode and payload (unmasked, short). The server's own keepalive pings are skipped
// unless want_pings.
int server_frame(int fd, std::string* payload, bool want_pings = false);
int server_frame_raw(int fd, std::string* payload) {
  uint8_t h[2];
  if (recv(fd, h, 2, MSG_WAITALL) != 2) return -1;
  payload->assign(h[1] & 0x7F, '\0');
  if (!payload->empty() && recv(fd, &(*payload)[0], payload->size(), MSG_WAITALL) != ssize_t(payload->size())) return -1;
  return h[0] & 0x0F;
}
int server_frame(int fd, std::string* payload, bool want_pings) {
  for (;;) {
    const int op = server_frame_raw(fd, payload);
    if (op != 0x9 || want_pings) return op;
  }
}

// The server under test, polled by the test thread while `client` runs.
vr::net::WebServer* g_web;
std::string g_last_ws;
int g_events = 0;
std::function<void()> g_tick;   // runs on the polling thread after each poll()

void run_with(const std::function<void()>& client) {
  std::atomic<bool> done{false};
  std::thread t([&] {
    client();
    done = true;
  });
  // The native clock is virtual (delay_ms does not sleep): a real millisecond per step keeps it in step
  // with the client thread, which works in real time.
  const auto t0 = std::chrono::steady_clock::now();
  while (!done && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10)) {
    g_web->poll();
    if (g_tick) g_tick();
    vr::delay_ms(1);
    usleep(1000);
  }
  t.join();
  TEST_ASSERT_TRUE(done.load());
}

void page(const vr::net::Request&, vr::net::Response& r) { r.send(200, "text/html", "<h1>hi</h1>"); }
void echo(const vr::net::Request& q, vr::net::Response& r) {
  std::string s = std::string(q.method) + " " + q.path + "?" + q.query + " " + std::string(q.body, q.body_len);
  r.send(201, "text/plain", s.c_str());
}
void silent(const vr::net::Request&, vr::net::Response&) {}
void on_ws(int, const char* d, size_t n) { g_last_ws.assign(d, n); }
void on_event(int, bool up) { g_events += up ? 1 : 100; }

}  // namespace

void setUp() {}
void tearDown() {}

void test_sha1_vectors() {
  TEST_ASSERT_EQUAL_STRING("da39a3ee5e6b4b0d3255bfef95601890afd80709", sha1_hex("").c_str());
  TEST_ASSERT_EQUAL_STRING("a9993e364706816aba3e25717850c26c9cd0d89d", sha1_hex("abc").c_str());
  TEST_ASSERT_EQUAL_STRING("84983e441c3bd26ebaae4aa1f95129e5e54670f1",   // two blocks (FIPS 180-2 example)
                           sha1_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").c_str());
}

void test_websocket_accept_key_rfc6455() {
  char out[29];
  const char* key = "dGhlIHNhbXBsZSBub25jZQ==";   // RFC 6455 section 1.3
  vr::net::web_detail::ws_accept(key, strlen(key), out);
  TEST_ASSERT_EQUAL_STRING("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", out);
}

void test_http_routes_and_errors() {
  vr::net::begin({"ssid", "pw"});
  static vr::net::WebServer web;
  g_web = &web;
  web.on("GET", "/", page);
  web.on("POST", "/api/led", echo);
  web.on("GET", "/silent", silent);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort)));
  std::string a, b, c, d, e, f;
  run_with([&] {
    auto ask = [](const std::string& req) {
      int fd = dial();
      send(fd, req.data(), req.size(), 0);
      std::string r = read_to_close(fd);
      close(fd);
      return r;
    };
    a = ask("GET / HTTP/1.1\r\nHost: x\r\n\r\n");
    b = ask("POST /api/led?x=1 HTTP/1.1\r\nContent-Length: 11\r\n\r\n{\"on\":true}");
    c = ask("GET /nothing HTTP/1.1\r\n\r\n");
    d = ask("DELETE / HTTP/1.1\r\n\r\n");
    e = ask("POST /api/led HTTP/1.1\r\nContent-Length: 5000\r\n\r\n");
    f = ask("GET /silent HTTP/1.1\r\n\r\n");
  });
  TEST_ASSERT_TRUE(a.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  TEST_ASSERT_TRUE(a.find("Content-Length: 11\r\n") != std::string::npos);
  TEST_ASSERT_TRUE(a.find("\r\n\r\n<h1>hi</h1>") != std::string::npos);
  TEST_ASSERT_TRUE(b.find("201 Created") != std::string::npos);
  TEST_ASSERT_TRUE(b.find("POST /api/led?x=1 {\"on\":true}") != std::string::npos);
  TEST_ASSERT_TRUE(c.rfind("HTTP/1.1 404", 0) == 0);
  TEST_ASSERT_TRUE(d.rfind("HTTP/1.1 405", 0) == 0);
  TEST_ASSERT_TRUE(e.rfind("HTTP/1.1 413", 0) == 0);
  TEST_ASSERT_TRUE(f.rfind("HTTP/1.1 500", 0) == 0);   // a handler that does not answer
  TEST_ASSERT_EQUAL_UINT(6, web.requests());
}

void test_accept_encoding_gzip() {
  using vr::net::web_detail::accepts_gzip;
  auto yes = [](const char* v) { return accepts_gzip(v, strlen(v)); };
  TEST_ASSERT_TRUE(yes("gzip, deflate, br, zstd"));   // Chrome
  TEST_ASSERT_TRUE(yes("GZIP"));
  TEST_ASSERT_TRUE(yes("identity, gzip;q=0.5"));
  TEST_ASSERT_TRUE(yes("*"));
  TEST_ASSERT_FALSE(yes("deflate, br"));
  TEST_ASSERT_FALSE(yes("gzip;q=0"));
  TEST_ASSERT_FALSE(yes("gzip; q=0.000"));
  TEST_ASSERT_FALSE(yes("x-gzip2"));
  TEST_ASSERT_FALSE(yes(""));
}

void test_gzip_asset_for_browsers_406_for_plain_clients() {
  static const uint8_t gz[] = {0x1f, 0x8b, 0x08, 0x00, 0x01, 0x02, 0x03};   // the bytes go out as they are
  static vr::net::WebServer web;
  g_web = &web;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.asset("/", "text/html; charset=utf-8", gz, sizeof(gz))));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 7)));
  std::string a, b, c;
  run_with([&] {
    auto ask = [](const std::string& req) {
      int fd = socket(AF_INET, SOCK_STREAM, 0);
      sockaddr_in sa{};
      sa.sin_family = AF_INET;
      sa.sin_port = htons(kPort + 7);
      sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
      timeval tv{3, 0};
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      send(fd, req.data(), req.size(), 0);
      std::string r = read_to_close(fd);
      close(fd);
      return r;
    };
    a = ask("GET / HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip, deflate\r\n\r\n");
    b = ask("GET / HTTP/1.1\r\nHost: x\r\n\r\n");
    c = ask("GET / HTTP/1.1\r\naccept-encoding: br, gzip;q=0\r\n\r\n");
  });
  TEST_ASSERT_TRUE(a.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  TEST_ASSERT_TRUE(a.find("Content-Encoding: gzip\r\n") != std::string::npos);
  TEST_ASSERT_TRUE(a.find("Content-Type: text/html; charset=utf-8\r\n") != std::string::npos);
  TEST_ASSERT_TRUE(a.find("Content-Length: 7\r\n") != std::string::npos);
  TEST_ASSERT_TRUE(a.size() >= 7 && memcmp(a.data() + a.size() - 7, gz, 7) == 0);
  TEST_ASSERT_TRUE(b.rfind("HTTP/1.1 406", 0) == 0);   // twin: no Accept-Encoding
  TEST_ASSERT_TRUE(b.find("Content-Encoding") == std::string::npos);
  TEST_ASSERT_TRUE(c.rfind("HTTP/1.1 406", 0) == 0);   // gzip refused with q=0
}

void test_websocket_messages_ping_and_close() {
  static vr::net::WebServer web;
  g_web = &web;
  web.websocket("/ws", on_ws, on_event);
  web.on("GET", "/", page);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 1)));
  std::string head, pushed, pong, closing;
  int op_push = -1, op_pong = -1, op_close = -1;
  std::string plain;
  bool pushed_once = false;
  g_tick = [&] {
    if (!pushed_once && !g_last_ws.empty() && web.clients() == 1) pushed_once = web.broadcast("{\"t\":1}") == 1;
  };
  run_with([&] {
    sockaddr_in sa{};
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(kPort + 1);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
    timeval tv{3, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    const std::string up = "GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                           "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
    send(fd, up.data(), up.size(), 0);
    head = read_head(fd);
    const std::string hello = client_frame(0x1, "led:1");
    send(fd, hello.data(), hello.size(), 0);
    while (g_last_ws.empty()) usleep(1000);   // the server got it
    // the server's push (the test thread calls broadcast below once a client is there)
    op_push = server_frame(fd, &pushed);
    // a plain HTTP request is still served while the WebSocket stays open
    int h = socket(AF_INET, SOCK_STREAM, 0);
    connect(h, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
    setsockopt(h, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    send(h, "GET / HTTP/1.1\r\n\r\n", 18, 0);
    plain = read_to_close(h);
    close(h);
    const std::string ping = client_frame(0x9, "p1");
    send(fd, ping.data(), ping.size(), 0);
    op_pong = server_frame(fd, &pong);
    const std::string bye = client_frame(0x8, std::string("\x03\xe8", 2));
    send(fd, bye.data(), bye.size(), 0);
    op_close = server_frame(fd, &closing);
    close(fd);
  });
  g_tick = nullptr;
  TEST_ASSERT_TRUE(head.rfind("HTTP/1.1 101 Switching Protocols\r\n", 0) == 0);
  TEST_ASSERT_TRUE(head.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != std::string::npos);
  TEST_ASSERT_EQUAL_STRING("led:1", g_last_ws.c_str());
  TEST_ASSERT_EQUAL(0x1, op_push);
  TEST_ASSERT_EQUAL_STRING("{\"t\":1}", pushed.c_str());
  TEST_ASSERT_TRUE(plain.rfind("HTTP/1.1 200 OK", 0) == 0);
  TEST_ASSERT_EQUAL(0xA, op_pong);
  TEST_ASSERT_EQUAL_STRING("p1", pong.c_str());
  TEST_ASSERT_EQUAL(0x8, op_close);
  TEST_ASSERT_EQUAL(0, web.clients());
  TEST_ASSERT_EQUAL(101, g_events);   // opened once, closed once
}

void test_too_many_websocket_clients_get_503() {
  // twin: the slots are VR_WEB_SOCKETS (2); a third upgrade is refused, the first two stay
  static vr::net::WebServer web;
  g_web = &web;
  web.websocket("/ws", on_ws);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 2)));
  std::string third;
  run_with([&] {
    const std::string up = "GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nSec-WebSocket-Key: AAAAAAAAAAAAAAAAAAAAAA==\r\n\r\n";
    int fds[3];
    for (int i = 0; i < 3; i++) {
      sockaddr_in sa{};
      fds[i] = socket(AF_INET, SOCK_STREAM, 0);
      sa.sin_family = AF_INET;
      sa.sin_port = htons(kPort + 2);
      sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      connect(fds[i], reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
      timeval tv{3, 0};
      setsockopt(fds[i], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      send(fds[i], up.data(), up.size(), 0);
      const std::string h = i < 2 ? read_head(fds[i]) : read_to_close(fds[i]);
      if (i == 2) third = h;
    }
    for (int fd : fds) close(fd);
  });
  TEST_ASSERT_TRUE(third.rfind("HTTP/1.1 503", 0) == 0);
}

void test_an_idle_connection_does_not_hold_up_others() {
  // A browser preconnect: a connection that sends nothing. Another request is answered at once meanwhile,
  // and the idle one is closed after VR_WEB_TIMEOUT_MS.
  static vr::net::WebServer web;
  g_web = &web;
  web.on("GET", "/", page);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 3)));
  long answered_ms = -1, idle_closed_ms = -1;
  run_with([&] {
    auto open_to = [] {
      int fd = socket(AF_INET, SOCK_STREAM, 0);
      sockaddr_in sa{};
      sa.sin_family = AF_INET;
      sa.sin_port = htons(kPort + 3);
      sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
      timeval tv{4, 0};
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      return fd;
    };
    const uint32_t t0 = vr::millis();
    int idle = open_to();
    usleep(50000);
    int fd = open_to();
    send(fd, "GET / HTTP/1.1\r\n\r\n", 18, 0);
    const std::string r = read_to_close(fd);
    close(fd);
    if (r.rfind("HTTP/1.1 200", 0) == 0) answered_ms = long(vr::millis() - t0);
    char b;
    if (recv(idle, &b, 1, 0) == 0) idle_closed_ms = long(vr::millis() - t0);   // the server gave up on it
    close(idle);
  });
  TEST_ASSERT_TRUE(answered_ms >= 0 && answered_ms < 300);
  TEST_ASSERT_TRUE(idle_closed_ms >= 1900 && idle_closed_ms < 3500);
}

void test_silent_connections_give_way_when_every_buffer_is_taken() {
  // Two browsers opening the page at once: their preconnects take both request buffers. The next request
  // is answered once a silent connection has waited VR_WEB_IDLE_MS, not after the full VR_WEB_TIMEOUT_MS.
  static vr::net::WebServer web;
  g_web = &web;
  web.on("GET", "/", page);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 6)));
  long answered_ms = -1;
  run_with([&] {
    auto open_to = [] {
      int fd = socket(AF_INET, SOCK_STREAM, 0);
      sockaddr_in sa{};
      sa.sin_family = AF_INET;
      sa.sin_port = htons(kPort + 6);
      sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
      timeval tv{4, 0};
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      return fd;
    };
    const uint32_t t0 = vr::millis();
    int idle1 = open_to(), idle2 = open_to();
    usleep(50000);
    int fd = open_to();
    send(fd, "GET / HTTP/1.1\r\n\r\n", 18, 0);
    const std::string r = read_to_close(fd);
    close(fd);
    if (r.rfind("HTTP/1.1 200", 0) == 0) answered_ms = long(vr::millis() - t0);
    close(idle1);
    close(idle2);
  });
  TEST_ASSERT_TRUE(answered_ms >= VR_WEB_IDLE_MS && answered_ms < VR_WEB_IDLE_MS + 400);
}

void test_a_request_in_pieces_is_put_together() {
  // A slow client: the head byte by byte and the body in two parts, read across many polls.
  static vr::net::WebServer web;
  g_web = &web;
  web.on("POST", "/api/led", echo);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 4)));
  std::string r;
  run_with([&] {
    sockaddr_in sa{};
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(kPort + 4);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
    timeval tv{3, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    const std::string head = "POST /api/led HTTP/1.1\r\nContent-Length: 11\r\n\r\n";
    for (char ch : head) {
      send(fd, &ch, 1, 0);
      usleep(2000);
    }
    send(fd, "{\"on\":", 6, 0);
    usleep(100000);
    send(fd, "true}", 5, 0);
    r = read_to_close(fd);
    close(fd);
  });
  TEST_ASSERT_TRUE(r.find("201 Created") != std::string::npos);
  TEST_ASSERT_TRUE(r.find("POST /api/led? {\"on\":true}") != std::string::npos);
}

void test_a_silent_websocket_client_is_dropped() {
  // A phone that left the network: it never answers the server's pings and is dropped after 3 intervals.
  // Twin: a client that answers them (as browsers do) stays.
  static vr::net::WebServer web;
  g_web = &web;
  g_events = 0;
  web.websocket("/ws", on_ws, on_event);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(web.begin(kPort + 5)));
  int clients_after = -1, pings_seen = 0;
  run_with([&] {
    const std::string up = "GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nSec-WebSocket-Key: AAAAAAAAAAAAAAAAAAAAAA==\r\n\r\n";
    int fds[2];
    for (int& fd : fds) {
      sockaddr_in sa{};
      fd = socket(AF_INET, SOCK_STREAM, 0);
      sa.sin_family = AF_INET;
      sa.sin_port = htons(kPort + 5);
      sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
      timeval tv{0, 50000};
      setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      send(fd, up.data(), up.size(), 0);
      read_head(fd);
    }
    // fds[0] answers pings, fds[1] stays silent; 1.2 s = 6 ping intervals
    for (uint32_t t0 = vr::millis(); vr::millis() - t0 < 1200;) {
      std::string payload;
      const int op = server_frame(fds[0], &payload, true);
      if (op == 0x9) {
        pings_seen++;
        const std::string pong = client_frame(0xA, payload);
        send(fds[0], pong.data(), pong.size(), 0);
      }
    }
    clients_after = g_web->clients();
    for (int fd : fds) close(fd);
  });
  TEST_ASSERT_TRUE(pings_seen >= 4);
  TEST_ASSERT_EQUAL(1, clients_after);     // the silent one went, the answering one stayed
  TEST_ASSERT_TRUE(g_events >= 102);       // two opened, at least the silent one left
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha1_vectors);
  RUN_TEST(test_websocket_accept_key_rfc6455);
  RUN_TEST(test_http_routes_and_errors);
  RUN_TEST(test_websocket_messages_ping_and_close);
  RUN_TEST(test_too_many_websocket_clients_get_503);
  RUN_TEST(test_an_idle_connection_does_not_hold_up_others);
  RUN_TEST(test_accept_encoding_gzip);
  RUN_TEST(test_gzip_asset_for_browsers_406_for_plain_clients);
  RUN_TEST(test_silent_connections_give_way_when_every_buffer_is_taken);
  RUN_TEST(test_a_request_in_pieces_is_put_together);
  RUN_TEST(test_a_silent_websocket_client_is_dropped);
  return UNITY_END();
}
