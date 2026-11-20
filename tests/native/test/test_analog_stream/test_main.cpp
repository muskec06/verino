// vr::AnalogStream on the native backend: samples at their own times on the simulated clock.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static uint16_t ramp(uint64_t us) { return uint16_t(us % 1000000u / 1000u); }   // 1 mV per ms, repeats each second

static void test_rate_and_values() {
  native::analog_set_mv(4, 1650);
  vr::AnalogStream s{4, 1000};
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(s.begin()));
  native::advance_us(999);
  TEST_ASSERT_EQUAL_UINT32(0, s.available());
  native::advance_us(1);
  TEST_ASSERT_EQUAL_UINT32(1, s.available());
  vr::delay_ms(99);
  uint16_t buf[200];
  TEST_ASSERT_EQUAL_UINT32(100, s.read(buf, 200));
  TEST_ASSERT_EQUAL_UINT16(2048, buf[0]);
  TEST_ASSERT_EQUAL_UINT16(1650, s.to_mv(buf[99]));
  TEST_ASSERT_EQUAL_UINT32(0, s.available());
}

static void test_samples_follow_the_wave_at_their_own_times() {
  native::analog_set_wave(5, ramp);
  vr::AnalogStream s{5, 100};   // every 10 ms
  s.begin();
  native::advance_ms(50);
  uint16_t buf[8];
  TEST_ASSERT_EQUAL_UINT32(5, s.read(buf, 8));
  for (int i = 0; i < 5; ++i) TEST_ASSERT_INT_WITHIN(1, 10 * (i + 1), s.to_mv(buf[i]));   // 10, 20 .. 50 mV
}

static void test_odd_rate_counts_exactly() {
  vr::AnalogStream s{4, 3};   // 333 333.3 us
  s.begin();
  native::advance_ms(10000);
  TEST_ASSERT_EQUAL_UINT32(30, s.available());
}

static void test_late_reader_loses_the_oldest() {
  native::analog_set_wave(5, ramp);
  vr::AnalogStream s{5, 1000};
  s.begin();
  native::advance_ms(300);                    // 300 samples, the ring holds 256
  TEST_ASSERT_EQUAL_UINT32(256, s.available());
  uint16_t first;
  s.read(&first, 1);
  TEST_ASSERT_INT_WITHIN(1, 45, s.to_mv(first));   // sample 45 (45 ms) is the oldest left
  TEST_ASSERT_EQUAL_UINT32(255, s.available());
}

static void test_one_stream_and_it_owns_the_adc() {
  native::analog_set_mv(6, 1000);
  vr::AnalogIn pot{6};
  pot.begin();
  TEST_ASSERT_TRUE(pot.read_mv().has_value());
  vr::AnalogStream a{4, 1000}, b{5, 1000}, bad{4, 0};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(bad.begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(a.begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(b.begin()));
  TEST_ASSERT_FALSE(pot.read_mv().has_value());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_rate_and_values);
  RUN_TEST(test_samples_follow_the_wave_at_their_own_times);
  RUN_TEST(test_odd_rate_counts_exactly);
  RUN_TEST(test_late_reader_loses_the_oldest);
  RUN_TEST(test_one_stream_and_it_owns_the_adc);
  return UNITY_END();
}
