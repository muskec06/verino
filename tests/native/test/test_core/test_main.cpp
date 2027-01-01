// Core basics on the native backend: Pin, interrupts, Every, AutoBegin, vr::begin, log.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <csetjmp>
#include <cstring>

namespace native = vr::native;

// Global Core objects register themselves for AutoBegin, as in an application.
vr::Pin led{2, vr::Output};
vr::Pin btn{13, vr::InputPullup};
vr::I2c bus{{0, 21, 22}};

void setUp() { native::log_quiet(true); }
void tearDown() {}

static void test_autobegin_starts_core_objects() {
  native::reset();
  TEST_ASSERT_FALSE(native::pin_configured(2));
  TEST_ASSERT_TRUE(vr::detail::AutoBegin::begin_all());
  TEST_ASSERT_TRUE(native::pin_configured(2));
  TEST_ASSERT_EQUAL(vr::Output, native::pin_mode(2));
  TEST_ASSERT_EQUAL(vr::InputPullup, native::pin_mode(13));
  TEST_ASSERT_TRUE(btn.read());  // pull-up idles high
}

// After the start an object begins where it is made, and the list does not keep it.
static void test_an_object_made_in_the_app_begins_at_once() {
  native::reset();
  {
    vr::Pin late{9, vr::Output};
    TEST_ASSERT_TRUE(native::pin_configured(9));
    TEST_ASSERT_EQUAL(vr::Output, native::pin_mode(9));
  }
  native::reset();
  TEST_ASSERT_TRUE(vr::detail::AutoBegin::begin_all());
  TEST_ASSERT_TRUE(native::pin_configured(2));
  TEST_ASSERT_FALSE(native::pin_configured(9));
}

static void test_pin_open_drain_idles_released() {
  native::reset();
  vr::Pin wire{7, vr::OpenDrain};
  TEST_ASSERT_TRUE(wire.begin() == vr::Err::Ok);
  TEST_ASSERT_EQUAL(vr::OpenDrain, native::pin_mode(7));
  TEST_ASSERT_TRUE(wire.read());   // released: the pull-up holds the line high
  wire.low();
  TEST_ASSERT_FALSE(wire.read());
  wire.high();
  TEST_ASSERT_TRUE(wire.read());
}

static void test_pin_output() {
  native::reset();
  led.begin();
  led.high();
  TEST_ASSERT_TRUE(native::pin_level(2));
  led.toggle();
  TEST_ASSERT_FALSE(led.read());
  led.write(true);
  TEST_ASSERT_TRUE(led.read());
  led.low();
  TEST_ASSERT_FALSE(native::pin_level(2));
  led.write(vr::High);   // Arduino's names, accepted because models write them
  TEST_ASSERT_TRUE(native::pin_level(2));
  led.write(vr::Low);
  TEST_ASSERT_FALSE(native::pin_level(2));
}

static int falls = 0, rises = 0;
static void test_pin_interrupts() {
  native::reset();
  btn.begin();
  falls = rises = 0;
  btn.on_falling([](void* ctx) { ++*static_cast<int*>(ctx); }, &falls);
  btn.on_rising([](void*) { ++rises; });
  native::drive(13, false);
  native::drive(13, false);  // no edge, no call
  native::drive(13, true);
  TEST_ASSERT_EQUAL(1, falls);
  TEST_ASSERT_EQUAL(1, rises);
}

static void test_every_is_non_blocking() {
  native::reset();
  vr::Every tick{100};
  TEST_ASSERT_FALSE(bool(tick));  // first period has not passed
  native::advance_ms(99);
  TEST_ASSERT_FALSE(bool(tick));
  native::advance_ms(1);
  TEST_ASSERT_TRUE(bool(tick));
  TEST_ASSERT_FALSE(bool(tick));  // fires once per period
  native::advance_ms(250);
  TEST_ASSERT_TRUE(bool(tick));   // late check fires once, no burst
  TEST_ASSERT_FALSE(bool(tick));
}

static void test_every_does_not_drift() {
  native::reset();
  vr::Every tick{100};
  native::advance_ms(105);           // checked 5 ms late
  TEST_ASSERT_TRUE(bool(tick));
  native::advance_ms(97);            // t = 202: the second period ended at 200
  TEST_ASSERT_TRUE(bool(tick));
  native::advance_ms(98);            // t = 300: due again (counting from the late check it would be 302)
  TEST_ASSERT_TRUE(bool(tick));
}

static void test_log_warn_level() {
  native::reset();
  vr::log::warn("low battery %d", 5);
  TEST_ASSERT_NOT_NULL(strstr(native::log_text(), "[W] low battery 5"));
}

static void test_every_survives_millis_wrap() {
  native::reset();
  native::set_micros(0xFFFFFFFFu - 50000);  // ~50 ms before the 32-bit micros wrap
  vr::Every tick{10};
  (void)bool(tick);
  native::advance_ms(10);
  TEST_ASSERT_TRUE(bool(tick));
}

static void test_delay_advances_clock() {
  native::reset();
  vr::delay_ms(5);
  vr::delay_us(250);
  TEST_ASSERT_EQUAL_UINT32(5, vr::millis());
  TEST_ASSERT_EQUAL_UINT32(5250, vr::micros());
}

static void test_noirq_holds_back_interrupts() {
  native::reset();
  btn.begin();
  falls = 0;
  btn.on_falling([](void* ctx) { ++*static_cast<int*>(ctx); }, &falls);
  {
    vr::NoIrq outer;
    native::drive(13, false);
    {
      vr::NoIrq inner;  // nests
    }
    TEST_ASSERT_EQUAL(0, falls);  // still masked after the inner lock ends
    native::drive(13, true);
  }
  TEST_ASSERT_EQUAL(1, falls);    // the pending edge ran when the outer lock ended
  native::drive(13, false);
  TEST_ASSERT_EQUAL(2, falls);    // and edges run at once again
}

static void test_pin_both_edges() {
  native::reset();
  btn.begin();
  falls = rises = 0;
  btn.on_falling([] { ++falls; });          // the form without a context
  btn.on_rising([](void*) { ++rises; });
  native::drive(13, false);
  native::drive(13, true);
  native::drive(13, false);
  TEST_ASSERT_EQUAL(2, falls);
  TEST_ASSERT_EQUAL(1, rises);
}

struct Good { static constexpr const char* kName = "GOOD"; int calls = 0; bool begin() { return ++calls > 0; } };
struct Bad { static constexpr const char* kName = "BAD"; int calls = 0; bool begin() { ++calls; return false; } };

static void test_begin_starts_all_and_names_failures() {
  native::reset();
  Good a, c;
  Bad b;
  TEST_ASSERT_FALSE(vr::begin(a, b, c));
  TEST_ASSERT_EQUAL(1, a.calls);
  TEST_ASSERT_EQUAL(1, b.calls);
  TEST_ASSERT_EQUAL(1, c.calls);  // a failure does not stop the others
  TEST_ASSERT_EQUAL_STRING(
      "[I] VR_SELFTEST GOOD PASS\n[I] VR_SELFTEST BAD FAIL\n[E] BAD failed to start\n"
      "[I] VR_SELFTEST GOOD PASS\n",
      native::log_text());
  TEST_ASSERT_TRUE(vr::begin(a, c));
}

static void test_log_format() {
  native::reset();
  vr::log::info("T: %.1f C", 21.46);
  vr::log::error("code %d", -3);
  TEST_ASSERT_EQUAL_STRING("[I] T: 21.5 C\n[E] code -3\n", native::log_text());
}

static std::jmp_buf fatal_jump;
static char fatal_msg[64];
static void test_fatal_calls_handler() {
  native::reset();
  native::set_fatal_handler([](const char* m) {
    std::strncpy(fatal_msg, m, sizeof fatal_msg - 1);
    std::longjmp(fatal_jump, 1);
  });
  if (setjmp(fatal_jump) == 0) {
    vr::log::fatal("no sensor %d", 2);
    TEST_FAIL_MESSAGE("fatal returned");
  }
  TEST_ASSERT_EQUAL_STRING("[F] no sensor 2\n", fatal_msg);
  native::set_fatal_handler(nullptr);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_autobegin_starts_core_objects);
  RUN_TEST(test_pin_output);
  RUN_TEST(test_pin_interrupts);
  RUN_TEST(test_noirq_holds_back_interrupts);
  RUN_TEST(test_pin_both_edges);
  RUN_TEST(test_every_is_non_blocking);
  RUN_TEST(test_every_survives_millis_wrap);
  RUN_TEST(test_every_does_not_drift);
  RUN_TEST(test_log_warn_level);
  RUN_TEST(test_delay_advances_clock);
  RUN_TEST(test_begin_starts_all_and_names_failures);
  RUN_TEST(test_an_object_made_in_the_app_begins_at_once);
  RUN_TEST(test_pin_open_drain_idles_released);
  RUN_TEST(test_log_format);
  RUN_TEST(test_fatal_calls_handler);
  return UNITY_END();
}
