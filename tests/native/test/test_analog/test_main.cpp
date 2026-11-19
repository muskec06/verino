// vr::AnalogIn on the native backend: the simulated ADC (12 bit, 3300 mV full scale).
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_reads_follow_the_set_voltage() {
  vr::AnalogIn a{34};
  TEST_ASSERT_FALSE(a.read_raw().has_value());   // before begin()
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(a.begin()));
  native::analog_set_mv(34, 1650);
  TEST_ASSERT_EQUAL_UINT16(2048, *a.read_raw());   // round(1650 * 4095 / 3300) = 2047.5 -> 2048
  TEST_ASSERT_EQUAL_UINT16(1650, *a.read_mv());
  native::analog_set_mv(34, 0);
  TEST_ASSERT_EQUAL_UINT16(0, *a.read_raw());
  native::analog_set_mv(34, 3300);
  TEST_ASSERT_EQUAL_UINT16(4095, *a.read_raw());
  native::analog_set_mv(34, 5000);                 // above VDDA: the converter saturates
  TEST_ASSERT_EQUAL_UINT16(4095, *a.read_raw());
  TEST_ASSERT_EQUAL_UINT16(3300, *a.read_mv());
}

static void test_busy_input_fails_like_adc2_with_wifi() {
  vr::AnalogIn a{4};
  a.begin();
  native::analog_set_mv(4, 1000);
  native::analog_unavailable(4, true);
  TEST_ASSERT_FALSE(a.read_raw().has_value());
  TEST_ASSERT_FALSE(a.read_mv().has_value());
  native::analog_unavailable(4, false);
  TEST_ASSERT_EQUAL_UINT16(1000, *a.read_mv());
}

static void test_inputs_are_independent() {
  vr::AnalogIn a{1}, b{2};
  a.begin();
  b.begin();
  native::analog_set_mv(1, 100);
  native::analog_set_mv(2, 2000);
  TEST_ASSERT_EQUAL_UINT16(100, *a.read_mv());
  TEST_ASSERT_EQUAL_UINT16(2000, *b.read_mv());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reads_follow_the_set_voltage);
  RUN_TEST(test_busy_input_fails_like_adc2_with_wifi);
  RUN_TEST(test_inputs_are_independent);
  return UNITY_END();
}
