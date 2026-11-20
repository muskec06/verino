// The Arduino layer's core functions on the native backend: attachInterrupt, noInterrupts, yield.
#include <unity.h>
#include <Arduino.h>
#include <verino_native.h>

namespace native = vr::native;

void setUp() { native::log_quiet(true); }
void tearDown() {}

static volatile int edges = 0;
static void count() { ++edges; }

static void test_attach_interrupt_modes() {
  pinMode(4, INPUT_PULLUP);
  edges = 0;
  attachInterrupt(digitalPinToInterrupt(4), count, FALLING);
  native::drive(4, false);
  native::drive(4, true);
  TEST_ASSERT_EQUAL(1, edges);
  attachInterrupt(digitalPinToInterrupt(4), count, CHANGE);
  native::drive(4, false);
  native::drive(4, true);
  TEST_ASSERT_EQUAL(3, edges);
  detachInterrupt(digitalPinToInterrupt(4));
  native::drive(4, false);
  TEST_ASSERT_EQUAL(3, edges);
}

static void test_no_interrupts_holds_edges_back() {
  pinMode(5, INPUT_PULLUP);
  edges = 0;
  attachInterrupt(5, count, FALLING);
  noInterrupts();
  noInterrupts();                  // not nested, as in Arduino
  native::drive(5, false);
  TEST_ASSERT_EQUAL(0, edges);     // held back
  interrupts();
  TEST_ASSERT_EQUAL(1, edges);     // delivered when interrupts are on again
  interrupts();
  yield();
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_attach_interrupt_modes);
  RUN_TEST(test_no_interrupts_holds_edges_back);
  return UNITY_END();
}
