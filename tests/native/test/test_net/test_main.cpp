// vr::net on the native backend: the simulated link drives up(), ip() and on_change().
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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_begin_brings_the_link_up);
  RUN_TEST(test_lost_and_regained_like_an_access_point);
  RUN_TEST(test_link_down_at_start_times_out_then_comes_up);
  RUN_TEST(test_no_callback_before_begin);
  RUN_TEST(test_sntp_time);
  return UNITY_END();
}
