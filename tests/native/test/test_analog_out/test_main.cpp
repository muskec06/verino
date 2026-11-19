// vr::AnalogOut on the native backend: two 8-bit DAC channels on pins 25 and 26, like the ESP32.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_raw_and_millivolts() {
  vr::AnalogOut dac{25};
  TEST_ASSERT_EQUAL_INT(-1, native::dac_raw(25));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(dac.begin()));
  TEST_ASSERT_EQUAL_INT(0, native::dac_raw(25));     // starts at 0 V
  TEST_ASSERT_TRUE(dac.write_raw(128));
  TEST_ASSERT_EQUAL_UINT16(1656, native::dac_mv(25));
  dac.write_mv(1650);
  TEST_ASSERT_EQUAL_INT(128, native::dac_raw(25));   // 127.5 rounds up
  dac.write_mv(12);
  TEST_ASSERT_EQUAL_INT(1, native::dac_raw(25));     // nearest step (12.9 mV)
  dac.write_mv(6);
  TEST_ASSERT_EQUAL_INT(0, native::dac_raw(25));
  dac.write_mv(3300);
  TEST_ASSERT_EQUAL_INT(255, native::dac_raw(25));
  dac.write_mv(5000);                                 // above the range: full scale
  TEST_ASSERT_EQUAL_INT(255, native::dac_raw(25));
  TEST_ASSERT_EQUAL_UINT16(3300, native::dac_mv(25));
}

static void test_every_millivolt_lands_on_the_nearest_step() {
  vr::AnalogOut dac{26};
  dac.begin();
  for (uint16_t mv = 0; mv <= 3300; ++mv) {
    dac.write_mv(mv);
    int32_t err = int32_t(native::dac_mv(26)) - mv;
    TEST_ASSERT_TRUE_MESSAGE(err >= -7 && err <= 7, "more than half a step away");
  }
}

static void test_pin_without_dac_and_twice() {
  vr::AnalogOut bad{4}, a{25}, b{25};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(bad.begin()));
  TEST_ASSERT_FALSE(bad.write_raw(1));
  a.begin();
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(b.begin()));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_raw_and_millivolts);
  RUN_TEST(test_every_millivolt_lands_on_the_nearest_step);
  RUN_TEST(test_pin_without_dac_and_twice);
  return UNITY_END();
}
