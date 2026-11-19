// vr::Counter and vr::Encoder on the native backend: edges made with drive() are counted.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;
using E = vr::Counter::Edge;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_counter_edges() {
  vr::Counter up{4}, down{5, E::Falling}, both{6, E::Both};
  for (vr::Counter* c : {&up, &down, &both}) TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(c->begin()));
  native::pulses(4, 100);
  native::pulses(5, 7);
  native::pulses(6, 7);
  TEST_ASSERT_EQUAL_UINT32(100, up.count());
  TEST_ASSERT_EQUAL_UINT32(7, down.count());
  TEST_ASSERT_EQUAL_UINT32(14, both.count());
  up.reset();
  native::pulses(4, 3);
  TEST_ASSERT_EQUAL_UINT32(3, up.count());
}

static void test_counter_runs_while_interrupts_are_off() {
  vr::Counter c{4};
  c.begin();
  {
    vr::NoIrq lock;
    native::pulses(4, 5);   // hardware counting does not wait for interrupts
    TEST_ASSERT_EQUAL_UINT32(5, c.count());
  }
}

static void test_counter_pin_used_twice_is_refused() {
  vr::Counter a{4}, b{4};
  a.begin();
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(b.begin()));
}

static void test_encoder_by_hand() {
  // A ahead of B: 00 -> 10 -> 11 -> 01 -> 00 is one cycle, 4 counts up; the reverse counts down.
  vr::Encoder knob{32, 33};
  knob.begin();
  native::drive(32, true);  native::drive(33, true);  native::drive(32, false); native::drive(33, false);
  TEST_ASSERT_EQUAL_INT32(4, knob.position());
  native::drive(33, true);  native::drive(32, true);  native::drive(33, false); native::drive(32, false);
  TEST_ASSERT_EQUAL_INT32(0, knob.position());
  native::drive(33, true);                            // one step back
  TEST_ASSERT_EQUAL_INT32(-1, knob.position());
}

static void test_encoder_long_runs_and_reset() {
  vr::Encoder knob{32, 33};
  knob.begin();
  native::quadrature(32, 33, 100001);
  TEST_ASSERT_EQUAL_INT32(100001, knob.position());
  native::quadrature(32, 33, -200002);
  TEST_ASSERT_EQUAL_INT32(-100001, knob.position());
  knob.reset();
  native::quadrature(32, 33, 8);
  TEST_ASSERT_EQUAL_INT32(8, knob.position());
}

static void test_encoder_needs_two_pins() {
  vr::Encoder bad{7, 7};
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(bad.begin()));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_counter_edges);
  RUN_TEST(test_counter_runs_while_interrupts_are_off);
  RUN_TEST(test_counter_pin_used_twice_is_refused);
  RUN_TEST(test_encoder_by_hand);
  RUN_TEST(test_encoder_long_runs_and_reset);
  RUN_TEST(test_encoder_needs_two_pins);
  return UNITY_END();
}
