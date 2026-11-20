// vr::Pwm on the native backend: duty, clamping, timer sharing by frequency.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <string.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_duty_and_clamp() {
  vr::Pwm led{2, 1000};
  TEST_ASSERT_FALSE(led.set_duty_permille(10));   // before begin()
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(led.begin()));
  TEST_ASSERT_EQUAL_UINT32(1000, native::pwm_hz(2));
  TEST_ASSERT_EQUAL_UINT16(0, native::pwm_duty_permille(2));   // starts off
  TEST_ASSERT_TRUE(led.set_duty_permille(250));
  TEST_ASSERT_EQUAL_UINT16(250, native::pwm_duty_permille(2));
  TEST_ASSERT_TRUE(led.set_duty_permille(4000));
  TEST_ASSERT_EQUAL_UINT16(1000, native::pwm_duty_permille(2));
}

static void test_same_frequency_shares_a_timer() {
  vr::Pwm a{1, 1000}, b{2, 1000}, c{3, 1000}, d{4, 1000}, e{5, 1000}, servo{6, 50};
  for (vr::Pwm* p : {&a, &b, &c, &d, &e, &servo}) TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(p->begin()));
  TEST_ASSERT_EQUAL_UINT32(50, native::pwm_hz(6));
  TEST_ASSERT_EQUAL_UINT32(1000, native::pwm_hz(5));
}

static void test_out_of_timers() {
  vr::Pwm p[9] = {vr::Pwm{10, 100}, vr::Pwm{11, 200}, vr::Pwm{12, 300}, vr::Pwm{13, 400}, vr::Pwm{14, 500},
                  vr::Pwm{15, 600}, vr::Pwm{16, 700}, vr::Pwm{17, 800}, vr::Pwm{18, 900}};
  for (int i = 0; i < 8; ++i) TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(p[i].begin()));
  TEST_ASSERT_EQUAL(int(vr::Err::Busy), int(p[8].begin()));   // eight timers, nine frequencies
  TEST_ASSERT_NOT_NULL(strstr(native::log_text(), "no PWM timer left for 900 Hz"));
  TEST_ASSERT_EQUAL_UINT32(0, native::pwm_hz(18));
}

static void test_zero_hz_is_invalid() {
  vr::Pwm p{20, 0};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(p.begin()));
}

static void test_set_hz_moves_the_timer() {
  vr::Pwm a{1, 1000}, b{2, 1000}, other{3, 50};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(a.set_hz(440)));   // before begin()
  for (vr::Pwm* p : {&a, &b, &other}) p->begin();
  b.set_duty_permille(300);
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(a.set_hz(440)));
  TEST_ASSERT_EQUAL_UINT32(440, a.hz());
  TEST_ASSERT_EQUAL_UINT32(440, native::pwm_hz(1));
  TEST_ASSERT_EQUAL_UINT32(440, native::pwm_hz(2));   // same timer: moves too, duty kept
  TEST_ASSERT_EQUAL_UINT16(300, native::pwm_duty_permille(2));
  TEST_ASSERT_EQUAL_UINT32(50, native::pwm_hz(3));    // another timer: unchanged
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(a.set_hz(0)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_duty_and_clamp);
  RUN_TEST(test_same_frequency_shares_a_timer);
  RUN_TEST(test_out_of_timers);
  RUN_TEST(test_zero_hz_is_invalid);
  RUN_TEST(test_set_hz_moves_the_timer);
  return UNITY_END();
}
