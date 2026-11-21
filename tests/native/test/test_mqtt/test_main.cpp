// vr::net::Mqtt on the native backend against a scripted broker on 127.0.0.1 (one thread, raw packets).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <unity.h>
#include <verino.h>
#include <verino_mqtt.h>
#include <verino_native.h>

#include <string>
#include <thread>

namespace {
int g_listen = -1;
uint16_t g_port = 0;

void start_listener() {
  g_listen = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  bind(g_listen, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
  listen(g_listen, 1);
  socklen_t len = sizeof(sa);
  getsockname(g_listen, reinterpret_cast<sockaddr*>(&sa), &len);
  g_port = ntohs(sa.sin_port);
}

// Reads one MQTT packet: returns type byte, body in *body.
int read_packet(int fd, std::string* body) {
  uint8_t t;
  if (recv(fd, &t, 1, MSG_WAITALL) != 1) return -1;
  size_t len = 0;
  for (int shift = 0;; shift += 7) {
    uint8_t b;
    if (recv(fd, &b, 1, MSG_WAITALL) != 1) return -1;
    len |= size_t(b & 0x7F) << shift;
    if (!(b & 0x80)) break;
  }
  body->assign(len, '\0');
  if (len && recv(fd, &(*body)[0], len, MSG_WAITALL) != ssize_t(len)) return -1;
  return t;
}
void send_raw(int fd, const std::string& s) { send(fd, s.data(), s.size(), 0); }
std::string publish_pkt(const std::string& topic, const std::string& payload, int qos, uint16_t id) {
  std::string body;
  body += char(topic.size() >> 8);
  body += char(topic.size() & 0xFF);
  body += topic;
  if (qos) {
    body += char(id >> 8);
    body += char(id & 0xFF);
  }
  body += payload;
  std::string p(1, char(0x30 | (qos << 1)));
  p += char(body.size());   // the tests keep packets under 128 bytes
  return p + body;
}

std::string g_topic, g_payload;
int g_messages = 0;
void on_msg(const char* topic, const uint8_t* data, size_t n) {
  g_topic = topic;
  g_payload.assign(reinterpret_cast<const char*>(data), n);
  ++g_messages;
}
}  // namespace

void setUp() {
  vr::native::reset();
  g_messages = 0;
  g_topic.clear();
  g_payload.clear();
}
void tearDown() {}

void test_needs_the_network_and_a_broker() {
  vr::net::Mqtt m;
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(m.connect("127.0.0.1", 1883)));   // network down
  vr::net::begin({"ssid", "pw"});
  start_listener();
  close(g_listen);   // nobody listens any more
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(m.connect("127.0.0.1", g_port, {}, 500)));
  TEST_ASSERT_FALSE(m.connected());
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(m.publish("t", "x")));
}

void test_connect_subscribe_publish_receive() {
  vr::net::begin({"ssid", "pw"});
  start_listener();
  std::string connect_body, sub_body, pub0_body, pub1_body, puback_body;
  int pub1_type = 0, connect_type = 0, sub_type = 0, puback_type = 0;   // checked after join (Unity is not thread-safe)
  std::thread broker([&] {
    int fd = accept(g_listen, nullptr, nullptr);
    std::string b;
    connect_type = read_packet(fd, &connect_body);
    send_raw(fd, std::string("\x20\x02\x00\x00", 4));                    // CONNACK accepted
    sub_type = read_packet(fd, &sub_body);
    send_raw(fd, std::string("\x90\x03", 2) + sub_body.substr(0, 2) + std::string("\x01", 1));   // SUBACK QoS 1
    read_packet(fd, &pub0_body);                                         // QoS 0 publish
    pub1_type = read_packet(fd, &pub1_body);                             // QoS 1 retained publish
    send_raw(fd, std::string("\x40\x02", 2) + pub1_body.substr(2 + 9, 2));   // PUBACK with its id ("dev/state": 9)
    send_raw(fd, publish_pkt("dev/cmd", "led on", 1, 77));                // a command, QoS 1
    puback_type = read_packet(fd, &puback_body);                         // the client acknowledges it
    read_packet(fd, &b);                                                 // DISCONNECT
    close(fd);
  });
  vr::net::Mqtt m;
  m.on_message(on_msg);
  vr::net::Mqtt::Options opt;
  opt.client_id = "dev-1";
  opt.keep_alive_s = 20;
  opt.user = "u";
  opt.password = "p";
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.connect("127.0.0.1", g_port, opt, 2000)));
  TEST_ASSERT_TRUE(m.connected());
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.subscribe("dev/cmd", 1)));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.publish("dev/count", "1")));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.publish("dev/state", "online", 1, true)));
  for (int i = 0; i < 200 && g_messages == 0; ++i) {
    m.poll();
    usleep(5000);
  }
  TEST_ASSERT_EQUAL(1, g_messages);
  TEST_ASSERT_EQUAL_STRING("dev/cmd", g_topic.c_str());
  TEST_ASSERT_EQUAL_STRING("led on", g_payload.c_str());
  m.disconnect();
  broker.join();
  close(g_listen);
  TEST_ASSERT_EQUAL_HEX8(0x10, connect_type);
  TEST_ASSERT_EQUAL_HEX8(0x82, sub_type);
  TEST_ASSERT_EQUAL_HEX8(0x40, puback_type);
  // CONNECT: "MQTT", level 4, flags user+password+clean, keep-alive 20, id, user, password
  TEST_ASSERT_EQUAL_MEMORY("\x00\x04MQTT\x04\xC2\x00\x14\x00\x05" "dev-1" "\x00\x01u\x00\x01p", connect_body.data(), 22);
  TEST_ASSERT_EQUAL_MEMORY("\x00\x07" "dev/cmd\x01", sub_body.data() + 2, 10);
  TEST_ASSERT_EQUAL_MEMORY("\x00\x09" "dev/count1", pub0_body.data(), 12);
  TEST_ASSERT_EQUAL_HEX8(0x33, pub1_type);   // PUBLISH, QoS 1, retain
  TEST_ASSERT_EQUAL_MEMORY("\x00\x4D", puback_body.data(), 2);   // id 77
}

void test_refused_connection() {
  vr::net::begin({"ssid", "pw"});
  start_listener();
  std::thread broker([&] {
    int fd = accept(g_listen, nullptr, nullptr);
    std::string b;
    read_packet(fd, &b);
    send_raw(fd, std::string("\x20\x02\x00\x05", 4));   // not authorized
    usleep(100000);
    close(fd);
  });
  vr::net::Mqtt m;
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(m.connect("127.0.0.1", g_port, {}, 2000)));
  TEST_ASSERT_FALSE(m.connected());
  broker.join();
  close(g_listen);
}

void test_broker_gone_is_noticed() {
  vr::net::begin({"ssid", "pw"});
  start_listener();
  std::thread broker([&] {
    int fd = accept(g_listen, nullptr, nullptr);
    std::string b;
    read_packet(fd, &b);
    send_raw(fd, std::string("\x20\x02\x00\x00", 4));
    usleep(50000);
    close(fd);   // the broker goes away
  });
  vr::net::Mqtt m;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.connect("127.0.0.1", g_port, {}, 2000)));
  broker.join();
  vr::Err e = vr::Err::Ok;
  for (int i = 0; i < 100 && e == vr::Err::Ok; ++i) {
    e = m.poll();
    usleep(5000);
  }
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(e));
  TEST_ASSERT_FALSE(m.connected());
  close(g_listen);
}

void test_slow_link_keeps_the_connection() {
  vr::net::begin({"ssid", "pw"});
  start_listener();
  std::thread broker([&] {
    int fd = accept(g_listen, nullptr, nullptr);
    std::string b;
    read_packet(fd, &b);
    send_raw(fd, std::string("\x20\x02\x00\x00", 4));
    const std::string p = publish_pkt("dev/cmd", "a slow message", 0, 0);
    for (size_t i = 0; i < p.size(); i += 6) {   // pieces with pauses longer than the old 2 s budget in total
      send_raw(fd, p.substr(i, 6));
      usleep(400000);
    }
    read_packet(fd, &b);   // DISCONNECT
    close(fd);
  });
  vr::net::Mqtt m;
  m.on_message(on_msg);
  vr::net::Mqtt::Options opt;
  opt.io_timeout_ms = 1000;   // no byte for 1 s: lost; each 0.4 s pause is fine
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.connect("127.0.0.1", g_port, opt, 2000)));
  for (int i = 0; i < 400 && g_messages == 0 && m.connected(); ++i) {
    m.poll();
    usleep(5000);
  }
  TEST_ASSERT_TRUE(m.connected());
  TEST_ASSERT_EQUAL_STRING("a slow message", g_payload.c_str());
  m.disconnect();
  broker.join();
  close(g_listen);
}

void test_silent_broker_is_found_while_publishing() {
  vr::net::begin({"ssid", "pw"});
  start_listener();
  volatile bool done = false;
  int pings = 0;
  std::thread broker([&] {
    int fd = accept(g_listen, nullptr, nullptr);
    std::string b;
    read_packet(fd, &b);
    send_raw(fd, std::string("\x20\x02\x00\x00", 4));
    timeval tv{0, 100000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    std::string all;
    while (!done) {   // reads everything, answers nothing (no PINGRESP): a link that died quietly
      char chunk[256];
      const ssize_t k = recv(fd, chunk, sizeof(chunk), 0);
      if (k > 0) all.append(chunk, size_t(k));
    }
    for (;;) {   // the client's loop runs on the simulated clock, far faster than this thread: drain the rest
      char chunk[256];
      const ssize_t k = recv(fd, chunk, sizeof(chunk), 0);
      if (k <= 0) break;   // 0: the client closed; -1: nothing more within 100 ms
      all.append(chunk, size_t(k));
    }
    for (size_t at = all.find("\xC0\x00", 0, 2); at != std::string::npos; at = all.find("\xC0\x00", at + 2, 2)) ++pings;
    close(fd);
  });
  vr::net::Mqtt m;
  vr::net::Mqtt::Options opt;
  opt.keep_alive_s = 2;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(m.connect("127.0.0.1", g_port, opt, 2000)));
  vr::Err e = vr::Err::Ok;
  uint32_t t0 = vr::millis(), lost_after = 0;
  for (int i = 0; i < 100 && e == vr::Err::Ok; ++i) {
    m.publish("dev/count", "1");   // every 200 ms: sending alone never needs a ping
    vr::native::advance_ms(200);
    e = m.poll();
    lost_after = vr::millis() - t0;
  }
  done = true;
  broker.join();
  close(g_listen);
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(e));
  TEST_ASSERT_FALSE(m.connected());
  TEST_ASSERT_GREATER_OR_EQUAL(1, pings);
  TEST_ASSERT_LESS_THAN_UINT32(5000, lost_after);   // ping after 2 s of silence, given up 3 s after the last answer
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_needs_the_network_and_a_broker);
  RUN_TEST(test_connect_subscribe_publish_receive);
  RUN_TEST(test_refused_connection);
  RUN_TEST(test_broker_gone_is_noticed);
  RUN_TEST(test_slow_link_keeps_the_connection);
  RUN_TEST(test_silent_broker_is_found_while_publishing);
  return UNITY_END();
}
