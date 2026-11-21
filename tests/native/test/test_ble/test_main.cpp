// vr::ble on the native backend: a simulated phone connects, writes, reads notifications.
#include <unity.h>
#include <verino.h>
#include <verino_ble.h>
#include <verino_native.h>

#include <cstring>

namespace {
int g_ups = 0, g_downs = 0;
void count(bool up) { (up ? g_ups : g_downs)++; }
}  // namespace

void setUp() {
  vr::native::reset();
  vr::native::ble_reset();
  g_ups = g_downs = 0;
}
void tearDown() {}

void test_begin_advertises_the_name() {
  TEST_ASSERT_EQUAL_STRING("", vr::native::ble_advertised_name());
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::ble::begin(nullptr)));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::ble::begin("verino-ble")));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(vr::ble::begin("again")));
  TEST_ASSERT_EQUAL_STRING("verino-ble", vr::native::ble_advertised_name());
}

void test_connect_write_notify_disconnect() {
  vr::ble::begin("verino-ble");
  vr::ble::on_change(count);
  TEST_ASSERT_EQUAL(0, int(vr::ble::print("lost")));   // nobody connected
  vr::native::ble_connect();
  TEST_ASSERT_TRUE(vr::ble::connected());
  TEST_ASSERT_EQUAL(1, g_ups);
  vr::native::ble_write("hi\n", 3);
  TEST_ASSERT_EQUAL(3, int(vr::ble::available()));
  char buf[8] = {};
  TEST_ASSERT_EQUAL(3, int(vr::ble::read(buf, sizeof(buf))));
  TEST_ASSERT_EQUAL_STRING("hi\n", buf);
  TEST_ASSERT_EQUAL(5, int(vr::ble::print("echo\n")));
  char got[16] = {};
  TEST_ASSERT_EQUAL(5, int(vr::native::ble_notified(got, sizeof(got))));
  TEST_ASSERT_EQUAL_STRING("echo\n", got);
  vr::native::ble_disconnect();
  TEST_ASSERT_FALSE(vr::ble::connected());
  TEST_ASSERT_EQUAL(1, g_downs);
}

void test_no_notifications_before_subscribe() {
  vr::ble::begin("verino-ble");
  vr::native::ble_connect(false);   // connected, notifications off
  TEST_ASSERT_EQUAL(0, int(vr::ble::print("x")));
}

void test_rx_buffer_keeps_the_newest_512_bytes() {
  vr::ble::begin("verino-ble");
  vr::native::ble_connect();
  char block[100];
  for (int i = 0; i < 6; ++i) {
    memset(block, 'a' + i, sizeof(block));
    vr::native::ble_write(block, sizeof(block));
  }
  TEST_ASSERT_EQUAL(512, int(vr::ble::available()));
  char head[13];
  TEST_ASSERT_EQUAL(13, int(vr::ble::read(head, sizeof(head))));
  TEST_ASSERT_EACH_EQUAL_CHAR('a', head, 12);   // 600 written: the oldest 88 'a's were dropped, 12 remain
  TEST_ASSERT_EQUAL_CHAR('b', head[12]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_begin_advertises_the_name);
  RUN_TEST(test_connect_write_notify_disconnect);
  RUN_TEST(test_no_notifications_before_subscribe);
  RUN_TEST(test_rx_buffer_keeps_the_newest_512_bytes);
  return UNITY_END();
}
