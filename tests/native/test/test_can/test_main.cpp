// vr::Can on the native backend: frames to and from the simulated bus, acceptance filter, queue limit.
#include <unity.h>
#include <verino.h>
#include <verino_can.h>
#include <verino_native.h>

namespace native = vr::native;
using vr::Err;
using vr::can::Frame;

vr::Can can{{0, 5, 4}, 500000};

static void echo(void*, const Frame& f) {   // a node that answers id + 1 with the data reversed
  Frame r(f.id + 1, f.len);
  for (int i = 0; i < f.len; ++i) r.data[i] = f.data[f.len - 1 - i];
  native::can_feed(0, r);
}

void setUp() {
  native::reset();
  native::log_quiet(true);
  can.begin();
  can.accept(0, 0);
  Frame junk;
  while (can.receive(junk)) {}
}
void tearDown() {}

static void test_send_reaches_the_bus() {
  TEST_ASSERT_EQUAL(int(Err::Ok), int(can.send(Frame(0x123, 3, {1, 2, 3}))));
  Frame f;
  TEST_ASSERT_TRUE(native::can_take(0, f));
  TEST_ASSERT_EQUAL_HEX32(0x123, f.id);
  TEST_ASSERT_EQUAL_UINT8(3, f.len);
  TEST_ASSERT_EQUAL_UINT8(3, f.data[2]);
  TEST_ASSERT_FALSE(f.ext);
  TEST_ASSERT_FALSE(native::can_take(0, f));
}

static void test_request_and_answer() {
  native::can_on_send(0, echo);
  can.send(Frame(0x7E0, 2, {0xAA, 0xBB}));
  Frame f;
  TEST_ASSERT_TRUE(can.receive(f, 10));
  TEST_ASSERT_EQUAL_HEX32(0x7E1, f.id);
  TEST_ASSERT_EQUAL_HEX8(0xBB, f.data[0]);
}

static void test_filter_and_extended_ids() {
  can.accept(0x100, 0x700);   // 0x100..0x1FF, standard only
  native::can_feed(0, Frame(0x1AB, 0));
  native::can_feed(0, Frame(0x2AB, 0));
  native::can_feed(0, Frame(0x1AB, 0, {}, true));
  Frame f;
  TEST_ASSERT_TRUE(can.receive(f));
  TEST_ASSERT_EQUAL_HEX32(0x1AB, f.id);
  TEST_ASSERT_FALSE(can.receive(f));
  can.accept(0x18FEF100, 0x1FFFFFFF, true);
  native::can_feed(0, Frame(0x18FEF100, 8, {}, true));
  TEST_ASSERT_TRUE(can.receive(f));
  TEST_ASSERT_TRUE(f.ext);
}

static void test_invalid_frames_and_no_ack() {
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(can.send(Frame(0x800, 0))));   // > 11 bits
  Frame big(0x10, 0);
  big.len = 9;
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(can.send(big)));
  native::can_ack(0, false);
  TEST_ASSERT_EQUAL(int(Err::Timeout), int(can.send(Frame(0x10, 0), 20)));
  TEST_ASSERT_EQUAL(int(vr::can::State::Passive), int(can.state()));
}

static void test_queue_full_drops() {
  for (int i = 0; i < 40; ++i) native::can_feed(0, Frame(uint32_t(i), 0));
  TEST_ASSERT_EQUAL(31u, can.available());   // one slot stays free in the ring
  TEST_ASSERT_EQUAL_UINT32(9, can.dropped());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_send_reaches_the_bus);
  RUN_TEST(test_request_and_answer);
  RUN_TEST(test_filter_and_extended_ids);
  RUN_TEST(test_invalid_frames_and_no_ack);
  RUN_TEST(test_queue_full_drops);
  return UNITY_END();
}
