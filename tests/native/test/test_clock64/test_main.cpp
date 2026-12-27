// vr::millis64() and vr::micros64(): the arithmetic the 32-bit chips use (backends/clock64.h) against a 64-bit clock, and the host's own.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include "backends/clock64.h"

void setUp() { vr::native::reset(); }
void tearDown() {}

// A chip's 32-bit clocks at the true time us; late_ms: millisecond ticks not yet counted (interrupts held off).
static uint32_t ms32(uint64_t us, uint32_t late_ms = 0) { return uint32_t(us / 1000 - late_ms); }

static void micros_with_rare_reads(uint32_t late_ms) {
  verino::detail::Clock64 c;
  uint64_t t = 5000;
  // steps from 1 us to 49 days: many turns of micros(), and of millis() in the end
  const uint64_t steps[] = {1, 999, 1000, 4294967295ull, 4294967296ull, 3600000000ull * 5, 86400000000ull * 49, 17, 86400000000ull * 49};
  for (int round = 0; round < 3; ++round)
    for (uint64_t s : steps) {
      t += s;
      TEST_ASSERT_EQUAL_UINT64(t, c.us(ms32(t, late_ms), uint32_t(t)));
    }
  TEST_ASSERT_TRUE(t / 1000 > (uint64_t(1) << 32));
  TEST_ASSERT_EQUAL_UINT64(t / 1000, c.ms(ms32(t)));
}
static void test_micros_with_rare_reads() { micros_with_rare_reads(0); }
static void test_micros_while_ticks_wait() { micros_with_rare_reads(4); }
static void test_millis_alone_turn_over() {
  verino::detail::Clock64 c;
  uint64_t ms = 0;
  for (int i = 0; i < 20; ++i) {
    ms += 86400000ull * 49;
    TEST_ASSERT_EQUAL_UINT64(ms, c.ms(uint32_t(ms)));
  }
}
static void test_clocks_that_drift_apart() {   // light sleep rounds the two clocks differently: the error of one interval counts, not the sum
  verino::detail::Clock64 c;
  uint64_t us = 0, ms = 0;
  for (int i = 0; i < 1000; ++i) {
    us += 7200000000ull;
    ms += 7200000ull - 60000ull;   // a minute in two hours, 16 hours in the end
    TEST_ASSERT_EQUAL_UINT64(us, c.us(uint32_t(ms), uint32_t(us)));
  }
}
static void test_host() {
  vr::delay_ms(4000000);
  vr::delay_ms(4000000);
  vr::delay_us(7);
  TEST_ASSERT_EQUAL_UINT64(8000000007ull, vr::micros64());
  TEST_ASSERT_EQUAL_UINT64(8000000ull, vr::millis64());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_micros_with_rare_reads);
  RUN_TEST(test_micros_while_ticks_wait);
  RUN_TEST(test_millis_alone_turn_over);
  RUN_TEST(test_clocks_that_drift_apart);
  RUN_TEST(test_host);
  return UNITY_END();
}
