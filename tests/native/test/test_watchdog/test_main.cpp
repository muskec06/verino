// vr::watchdog and vr::reset_reason on the native backend.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_watchdog.h>
#include <cstring>

namespace native = vr::native;
using vr::Reset;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_power_on_and_names() {
  TEST_ASSERT_EQUAL(int(Reset::PowerOn), int(vr::reset_reason()));
  TEST_ASSERT_EQUAL_STRING("power-on", vr::reset_name(Reset::PowerOn));
  TEST_ASSERT_EQUAL_STRING("watchdog", vr::reset_name(Reset::Watchdog));
  TEST_ASSERT_EQUAL_STRING("other", vr::reset_name(Reset::Other));
  native::set_reset_reason(uint8_t(Reset::Watchdog));
  TEST_ASSERT_EQUAL(int(Reset::Watchdog), int(vr::reset_reason()));
}

static void test_not_started_never_expires() {
  native::advance_ms(100000);
  TEST_ASSERT_FALSE(native::watchdog_expired());
  TEST_ASSERT_EQUAL_UINT32(0, native::watchdog_timeout_ms());
}

static void test_feed_in_time_keeps_it_quiet() {
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::watchdog::begin(500)));
  for (int i = 0; i < 20; ++i) {
    native::advance_ms(499);
    TEST_ASSERT_FALSE(native::watchdog_expired());
    vr::watchdog::feed();
  }
}

static void test_missed_feed_expires() {
  vr::watchdog::begin(500);
  native::advance_ms(499);
  TEST_ASSERT_FALSE(native::watchdog_expired());
  native::advance_ms(1);
  TEST_ASSERT_TRUE(native::watchdog_expired());
}

static void test_bad_timeouts_are_refused() {
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::watchdog::begin(0)));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::watchdog::begin(3600001)));
  TEST_ASSERT_EQUAL_UINT32(0, native::watchdog_timeout_ms());
}

static void test_restart_is_recorded() {
  vr::restart();
  vr::restart();
  TEST_ASSERT_EQUAL_UINT(2, native::restart_count());
  TEST_ASSERT_NOT_NULL(strstr(native::log_text(), "restart"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_power_on_and_names);
  RUN_TEST(test_not_started_never_expires);
  RUN_TEST(test_feed_in_time_keeps_it_quiet);
  RUN_TEST(test_missed_feed_expires);
  RUN_TEST(test_bad_timeouts_are_refused);
  RUN_TEST(test_restart_is_recorded);
  return UNITY_END();
}
