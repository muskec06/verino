// vr::Timer on the native backend: callbacks run at their own times while the simulated clock moves.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <backends/wall_clock.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

struct Log { uint32_t n = 0; uint32_t at[16] = {}; };
static void record(void* p) {
  Log& l = *static_cast<Log*>(p);
  if (l.n < 16) l.at[l.n] = vr::micros();
  ++l.n;
}

static void test_runs_at_its_period() {
  Log l;
  vr::Timer t{vr::hz(1000), record, &l};
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(t.begin()));
  native::advance_us(999);
  TEST_ASSERT_EQUAL_UINT32(0, l.n);
  native::advance_us(1);
  TEST_ASSERT_EQUAL_UINT32(1, l.n);
  TEST_ASSERT_EQUAL_UINT32(1000, l.at[0]);   // the clock reads the callback's own time
  vr::delay_ms(5);
  TEST_ASSERT_EQUAL_UINT32(6, l.n);
  TEST_ASSERT_EQUAL_UINT32(6000, l.at[5]);
}

static void test_odd_frequency_does_not_drift() {
  Log l;
  vr::Timer t{3, record, &l};   // 333 333.3 us
  t.begin();
  native::advance_ms(10000);
  TEST_ASSERT_EQUAL_UINT32(30, l.n);
  TEST_ASSERT_EQUAL_UINT32(333333, l.at[0]);
  TEST_ASSERT_EQUAL_UINT32(666667, l.at[1]);
  TEST_ASSERT_EQUAL_UINT32(1000000, l.at[2]);
}

static void test_two_timers_in_time_order() {
  static char order[16];
  static int n;
  n = 0;
  vr::Timer a{1000, [] { order[n++] = 'a'; }};   // the form without a context
  vr::Timer b{400, [](void*) { order[n++] = 'b'; }};   // 2500 us
  a.begin();
  b.begin();
  native::advance_ms(5);
  order[n] = 0;
  TEST_ASSERT_EQUAL_STRING("aabaaab", order);   // a at 1..5 ms, b at 2.5 and 5 ms; a tie runs a first
}

static void test_stop_and_start() {
  Log l;
  vr::Timer t{1000, record, &l};
  t.begin();
  native::advance_ms(3);
  t.stop();
  native::advance_ms(10);
  TEST_ASSERT_EQUAL_UINT32(3, l.n);
  t.start();                  // a full period from now
  native::advance_us(999);
  TEST_ASSERT_EQUAL_UINT32(3, l.n);
  native::advance_us(1);
  TEST_ASSERT_EQUAL_UINT32(4, l.n);
  TEST_ASSERT_EQUAL_UINT32(14000, l.at[3]);
}

static void test_masked_periods_run_once_after() {
  Log l;
  vr::Timer t{1000, record, &l};
  t.begin();
  {
    vr::NoIrq lock;
    vr::delay_ms(5);          // five periods pass with interrupts off
    TEST_ASSERT_EQUAL_UINT32(0, l.n);
  }
  TEST_ASSERT_EQUAL_UINT32(1, l.n);   // one pending flag, not five calls
  vr::delay_ms(1);
  TEST_ASSERT_EQUAL_UINT32(2, l.n);
}

static void test_survives_the_micros_wrap() {
  Log l;
  native::set_micros(0xFFFFFFFFu - 1500);
  vr::Timer t{1000, record, &l};
  t.begin();
  native::advance_ms(4);
  TEST_ASSERT_EQUAL_UINT32(4, l.n);
}

static void test_bad_arguments() {
  vr::Timer zero{0, record}, fast{200000, record}, none{10, nullptr};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(zero.begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(fast.begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(none.begin()));
  void (*no_plain)() = nullptr;
  vr::Timer none_plain{10, no_plain};   // a null plain callback is refused too, never called
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(none_plain.begin()));
}

static void test_wall_clock_goes_on_over_the_turn_of_millis() {
  vr::detail::WallClock w;
  TEST_ASSERT_TRUE(w.read(5) == 0);   // not set
  const int64_t start = 1790000000000;
  uint32_t tick = 0xFFFFFF00u;
  w.set(start, tick);
  const uint32_t day = 86400000u;
  for (int64_t d = 1; d <= 200; ++d) {   // read once a day; the tick turns over four times
    tick += day;
    TEST_ASSERT_TRUE(w.read(tick) == start + d * day);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_runs_at_its_period);
  RUN_TEST(test_odd_frequency_does_not_drift);
  RUN_TEST(test_two_timers_in_time_order);
  RUN_TEST(test_stop_and_start);
  RUN_TEST(test_masked_periods_run_once_after);
  RUN_TEST(test_survives_the_micros_wrap);
  RUN_TEST(test_bad_arguments);
  RUN_TEST(test_wall_clock_goes_on_over_the_turn_of_millis);
  return UNITY_END();
}
