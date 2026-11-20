// vr::sleep on the native backend: light sleep ends by time or pin; deep sleep is recorded.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_sleep.h>

namespace native = vr::native;
using vr::sleep::Wake;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

vr::Pin btn{4, vr::InputPullup};

static void test_power_on_reason() { TEST_ASSERT_EQUAL(int(Wake::PowerOn), int(vr::sleep::reason())); }

static void test_light_sleep_by_timer() {
  btn.begin();
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::sleep::light(250, 4, false)));
  TEST_ASSERT_EQUAL_UINT32(250, vr::millis());
  TEST_ASSERT_EQUAL(int(Wake::Timer), int(vr::sleep::reason()));
}

static void tick_press(void*) { native::drive(4, false); }

static void test_light_sleep_by_pin() {
  btn.begin();
  vr::Timer press{10, tick_press};   // presses the button at 100 ms
  press.begin();
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::sleep::light(vr::sleep::kNoTimer, 4, false)));
  TEST_ASSERT_EQUAL(int(Wake::Pin), int(vr::sleep::reason()));
  TEST_ASSERT_EQUAL_UINT32(100, vr::millis());
  press.stop();
}

static void test_no_wake_source_is_refused() {
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::sleep::light(0)));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(vr::sleep::deep(0)));
}

static void test_deep_sleep_recorded() {
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(vr::sleep::deep(60000, 4, false)));
  TEST_ASSERT_EQUAL(1u, native::deep_sleep_count());
  TEST_ASSERT_EQUAL_UINT32(60000, native::deep_sleep_ms());
  TEST_ASSERT_EQUAL(4, native::deep_sleep_pin());
  native::set_wake_reason(1);
  TEST_ASSERT_EQUAL(int(Wake::Timer), int(vr::sleep::reason()));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_power_on_reason);
  RUN_TEST(test_light_sleep_by_timer);
  RUN_TEST(test_light_sleep_by_pin);
  RUN_TEST(test_no_wake_source_is_refused);
  RUN_TEST(test_deep_sleep_recorded);
  return UNITY_END();
}
