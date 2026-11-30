// vr::net on the native backend: the simulated link drives up(), ip() and on_change(); Tcp and Udp run over
// the host's sockets (bsd_sockets.ipp, shared with ESP32).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_net.h>

namespace {
int g_ups = 0, g_downs = 0;
void count(bool up) { (up ? g_ups : g_downs)++; }
}  // namespace

void setUp() {
  vr::native::reset();
  g_ups = g_downs = 0;
}
void tearDown() {}

void test_begin_brings_the_link_up() {
  TEST_ASSERT_FALSE(vr::net::up());
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::net::begin({"ssid", "pw"})));
  TEST_ASSERT_TRUE(vr::net::up());
  TEST_ASSERT_EQUAL_STRING("127.0.0.1", vr::net::ip());
  TEST_ASSERT_EQUAL_STRING("native (sim)", vr::net::link());
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(vr::net::begin({"ssid", "pw"})));
}

void test_lost_and_regained_like_an_access_point() {
  vr::net::on_change(count);   // the form without a context
  vr::net::begin({"ssid", "pw"});
  TEST_ASSERT_EQUAL(1, g_ups);
  vr::native::net_link(false);
  TEST_ASSERT_FALSE(vr::net::up());
  TEST_ASSERT_EQUAL_STRING("", vr::net::ip());
  TEST_ASSERT_EQUAL(1, g_downs);
  vr::native::net_link(false);   // no change, no call
  TEST_ASSERT_EQUAL(1, g_downs);
  vr::native::net_link(true);
  TEST_ASSERT_TRUE(vr::net::up());
  TEST_ASSERT_EQUAL(2, g_ups);
}

void test_link_down_at_start_times_out_then_comes_up() {
  int calls = 0;
  vr::net::on_change([](bool up, void* c) { if (up) ++*static_cast<int*>(c); }, &calls);
  vr::native::net_link(false);
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(vr::net::begin({"ssid", "pw"})));
  TEST_ASSERT_FALSE(vr::net::up());
  vr::native::net_link(true);
  TEST_ASSERT_TRUE(vr::net::up());
  TEST_ASSERT_EQUAL(1, calls);
}

void test_no_callback_before_begin() {
  vr::net::on_change(count);
  vr::native::net_link(false);
  vr::native::net_link(true);
  TEST_ASSERT_EQUAL(0, g_ups + g_downs);   // not started: the link alone gives no address
}

void test_sntp_time() {
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::net::sync_time()));   // network down
  vr::net::begin({"ssid", "pw"});
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(vr::net::sync_time("10.0.2.100", 100)));   // no server
  TEST_ASSERT_FALSE(vr::net::time_synced());
  TEST_ASSERT_EQUAL_INT64(0, vr::net::unix_time());
  vr::native::net_sntp_time(1795165200);   // 2026-11-20T09:00:00Z
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::net::sync_time()));
  TEST_ASSERT_TRUE(vr::net::time_synced());
  vr::delay_ms(2500);
  TEST_ASSERT_EQUAL_INT64(1795165202, vr::net::unix_time());
}

namespace {
// A listening TCP socket on 127.0.0.1; returns its fd, the port in *port.
int listener(uint16_t* port) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  bind(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
  listen(fd, 1);
  socklen_t len = sizeof(sa);
  getsockname(fd, reinterpret_cast<sockaddr*>(&sa), &len);
  *port = ntohs(sa.sin_port);
  return fd;
}
}  // namespace

void test_tcp_and_resolve_need_the_network() {
  vr::net::Tcp tcp;
  char ip[16];
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(tcp.connect("127.0.0.1", 80)));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::net::resolve("127.0.0.1", ip, sizeof(ip))));
  vr::net::begin({"ssid", "pw"});
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::net::resolve("127.0.0.1", ip, sizeof(ip))));
  TEST_ASSERT_EQUAL_STRING("127.0.0.1", ip);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::net::resolve("localhost", ip, sizeof(ip))));
  TEST_ASSERT_EQUAL_STRING("127.0.0.1", ip);
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::net::resolve("no-such-host.invalid", ip, sizeof(ip))));
}

void test_tcp_server_accepts_and_answers() {
  vr::net::TcpServer srv;
  vr::net::Tcp none;
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(srv.accept(none)));   // not listening
  vr::net::begin({"ssid", "pw"});
  uint16_t port;
  const int probe = listener(&port);   // a free port
  close(probe);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(srv.begin(port)));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(srv.begin(port)));
  vr::net::Tcp conn;
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(srv.accept(conn)));   // nobody yet, no wait
  vr::net::Tcp client;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(client.connect("127.0.0.1", port, 1000)));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(srv.accept(conn, 1000)));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(srv.accept(conn)));      // conn still open
  TEST_ASSERT_EQUAL(15, int(client.write("GET /status\r\n\r\n")));
  char req[32] = {};
  TEST_ASSERT_EQUAL(15, int(conn.read(req, sizeof(req), 1000)));
  TEST_ASSERT_EQUAL_STRING("GET /status\r\n\r\n", req);
  TEST_ASSERT_EQUAL(2, int(conn.write("ok")));
  conn.close();
  char got[8] = {};
  TEST_ASSERT_EQUAL(2, int(client.read(got, sizeof(got), 1000)));
  TEST_ASSERT_EQUAL_STRING("ok", got);
  client.close();
  srv.close();
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(client.connect("127.0.0.1", port, 500)));   // closed: refused
}

void test_tcp_round_trip_and_close() {
  vr::net::begin({"ssid", "pw"});
  uint16_t port;
  const int srv = listener(&port);
  vr::net::Tcp tcp;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(tcp.connect("127.0.0.1", port, 1000)));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(tcp.connect("127.0.0.1", port, 1000)));
  const int peer = accept(srv, nullptr, nullptr);
  TEST_ASSERT_EQUAL(4, int(tcp.write("ping")));
  char got[8] = {};
  TEST_ASSERT_EQUAL(4, int(recv(peer, got, sizeof(got), 0)));
  TEST_ASSERT_EQUAL_STRING("ping", got);
  TEST_ASSERT_EQUAL(0, int(tcp.read(got, sizeof(got))));   // nothing yet, no wait
  send(peer, "pong", 4, 0);
  close(peer);   // the server closes after its answer: the bytes are still there to read
  char buf[8] = {};
  TEST_ASSERT_EQUAL(4, int(tcp.read(buf, sizeof(buf), 1000)));
  TEST_ASSERT_EQUAL_STRING("pong", buf);
  TEST_ASSERT_FALSE(tcp.connected());
  tcp.close();
  close(srv);
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(tcp.connect("127.0.0.1", port, 500)));   // nobody listens
}

void test_udp_round_trip() {
  vr::net::begin({"ssid", "pw"});
  vr::net::Udp a, b;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(a.begin(0)));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(b.begin(47123)));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(a.send("127.0.0.1", 47123, "hello", 5)));
  char buf[4] = {};
  char from[16];
  uint16_t from_port = 0;
  TEST_ASSERT_EQUAL(4, int(b.receive(buf, sizeof(buf), 1000, from, &from_port)));   // cut to the buffer
  TEST_ASSERT_EQUAL_MEMORY("hell", buf, 4);
  TEST_ASSERT_EQUAL_STRING("127.0.0.1", from);
  TEST_ASSERT_NOT_EQUAL(0, from_port);
  TEST_ASSERT_EQUAL(0, int(b.receive(buf, sizeof(buf))));   // the rest of the datagram was dropped
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_begin_brings_the_link_up);
  RUN_TEST(test_lost_and_regained_like_an_access_point);
  RUN_TEST(test_link_down_at_start_times_out_then_comes_up);
  RUN_TEST(test_no_callback_before_begin);
  RUN_TEST(test_sntp_time);
  RUN_TEST(test_tcp_and_resolve_need_the_network);
  RUN_TEST(test_tcp_round_trip_and_close);
  RUN_TEST(test_tcp_server_accepts_and_answers);
  RUN_TEST(test_udp_round_trip);
  return UNITY_END();
}
