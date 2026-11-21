// vr::espnow on the native backend: sends recorded, devices in range acknowledge, packets injected.
#include <unity.h>
#include <verino.h>
#include <verino_espnow.h>
#include <verino_native.h>

#include <string>

namespace {
std::string g_got;
vr::espnow::Mac g_from{};
void on_packet(const vr::espnow::Mac& from, const uint8_t* data, size_t n) {
  g_from = from;
  g_got.assign(reinterpret_cast<const char*>(data), n);
}
}  // namespace

void setUp() {
  vr::native::reset();
  vr::native::espnow_reset();
  g_got.clear();
}
void tearDown() {}

void test_mac_text_round_trip() {
  vr::espnow::Mac m;
  TEST_ASSERT_TRUE(vr::espnow::parse("24:6F:28:aa:bb:0c", &m));
  char t[18];
  vr::espnow::text(m, t);
  TEST_ASSERT_EQUAL_STRING("24:6f:28:aa:bb:0c", t);
  TEST_ASSERT_FALSE(vr::espnow::parse("24:6f:28:aa:bb", &m));
  TEST_ASSERT_FALSE(vr::espnow::parse("24:6f:28:aa:bb:cc:dd", &m));
  TEST_ASSERT_FALSE(vr::espnow::parse("24-6f-28-aa-bb-cc", &m));
}

void test_send_needs_begin_and_fits_250_bytes() {
  uint8_t big[251] = {};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::espnow::send(vr::espnow::kBroadcast, "x")));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::espnow::begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(vr::espnow::begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::espnow::send(vr::espnow::kBroadcast, big, sizeof(big))));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::espnow::send(vr::espnow::kBroadcast, big, 250)));
}

void test_unicast_acknowledged_only_in_range() {
  vr::espnow::Mac near, far;
  vr::espnow::parse("24:6f:28:aa:bb:cc", &near);
  vr::espnow::parse("24:6f:28:99:99:99", &far);
  vr::native::espnow_peer(near);
  vr::espnow::begin();
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::espnow::send(near, "pong")));
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(vr::espnow::send(far, "pong")));
  TEST_ASSERT_EQUAL(2, int(vr::native::espnow_sent_count()));
  const auto& p = vr::native::espnow_sent(0);
  TEST_ASSERT_TRUE(p.to == near);
  TEST_ASSERT_EQUAL(4, int(p.n));
  TEST_ASSERT_EQUAL_MEMORY("pong", p.data, 4);
}

void test_receive_goes_to_the_handler() {
  vr::espnow::Mac from;
  vr::espnow::parse("24:6f:28:aa:bb:cc", &from);
  vr::espnow::on_receive(on_packet);
  vr::native::espnow_receive(from, "ping", 4);
  TEST_ASSERT_EQUAL_STRING("", g_got.c_str());   // not started: nothing arrives
  vr::espnow::begin();
  vr::native::espnow_receive(from, "ping", 4);
  TEST_ASSERT_EQUAL_STRING("ping", g_got.c_str());
  TEST_ASSERT_TRUE(g_from == from);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_mac_text_round_trip);
  RUN_TEST(test_send_needs_begin_and_fits_250_bytes);
  RUN_TEST(test_unicast_acknowledged_only_in_range);
  RUN_TEST(test_receive_goes_to_the_handler);
  return UNITY_END();
}
