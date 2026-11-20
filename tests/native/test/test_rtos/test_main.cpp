// verino_rtos.h on the native backend: queues, signals and mutexes, single-threaded; waits move the simulated
// clock, so timer callbacks (stand-ins for interrupts) can deliver while a test waits.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_rtos.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_queue_is_fifo_and_bounded() {
  vr::Queue<int, 3> q;
  TEST_ASSERT_EQUAL(3, int(q.capacity()));
  for (int i = 1; i <= 3; ++i) TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(q.send(i)));
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(q.send(4)));   // full, no wait
  TEST_ASSERT_EQUAL(3, int(q.size()));
  for (int i = 1; i <= 3; ++i) TEST_ASSERT_EQUAL(i, *q.receive(0));
  TEST_ASSERT_FALSE(q.receive(0).has_value());
}

static void test_receive_waits_at_least_the_timeout() {
  vr::Queue<uint32_t, 4> q;
  uint32_t t0 = vr::millis();
  TEST_ASSERT_FALSE(q.receive(25).has_value());
  TEST_ASSERT_UINT32_WITHIN(1, 25, vr::millis() - t0);
}

struct Feed { vr::Queue<uint32_t, 4>* q; vr::Signal* s; };
static void from_interrupt(void* p) {   // runs inside the simulated clock, like an interrupt
  auto* f = static_cast<Feed*>(p);
  f->q->send(vr::millis());
  f->s->give();
}

static void test_interrupt_fills_queue_while_waiting() {
  vr::Queue<uint32_t, 4> q;
  vr::Signal s;
  Feed f{&q, &s};
  vr::Timer t{50, from_interrupt, &f};   // every 20 ms
  t.begin();
  auto v = q.receive(100);
  TEST_ASSERT_TRUE(v.has_value());
  TEST_ASSERT_EQUAL_UINT32(20, *v);
  TEST_ASSERT_TRUE(s.wait(0));           // given once by that callback
  TEST_ASSERT_FALSE(s.wait(0));          // cleared by the wait
  TEST_ASSERT_TRUE(s.wait(30));          // the next callback at 40 ms
  TEST_ASSERT_EQUAL_UINT32(40, vr::millis());
}

static void test_signal_collapses_gives() {
  vr::Signal s;
  s.give();
  s.give();
  TEST_ASSERT_TRUE(s.wait(0));
  TEST_ASSERT_FALSE(s.wait(5));
}

static void test_lock_releases_at_scope_end_and_reports_deadlock() {
  vr::Mutex m;
  {
    vr::Lock l{m, 10};
    TEST_ASSERT_TRUE(bool(l));
    vr::Lock again{m, 10};               // the same task again: not recursive
    TEST_ASSERT_FALSE(bool(again));
    TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(again.err()));
  }
  vr::Lock after{m, 0};
  TEST_ASSERT_TRUE(bool(after));
}

static void test_task_does_not_run_on_native() {
  static vr::Task<2048> t{"worker", 2, [] {}};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(t.start()));
  TEST_ASSERT_FALSE(t.running());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_queue_is_fifo_and_bounded);
  RUN_TEST(test_receive_waits_at_least_the_timeout);
  RUN_TEST(test_interrupt_fills_queue_while_waiting);
  RUN_TEST(test_signal_collapses_gives);
  RUN_TEST(test_lock_releases_at_scope_end_and_reports_deadlock);
  RUN_TEST(test_task_does_not_run_on_native);
  return UNITY_END();
}
