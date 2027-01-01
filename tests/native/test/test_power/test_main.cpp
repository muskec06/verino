// vr::power on the native backend.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_power.h>

namespace native = vr::native;
namespace power = vr::power;

static int calls;
void setUp() { native::reset(); native::log_quiet(true); calls = 0; }
void tearDown() {}

static void test_a_fall_is_told_once() {
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(power::warn(2750, [] { ++calls; })));
  TEST_ASSERT_EQUAL_UINT32(2800, power::level_mv());   // the lowest level that is at least the one asked for
  native::set_supply_mv(2800);
  TEST_ASSERT_FALSE(power::fell());
  native::set_supply_mv(2799);
  TEST_ASSERT_EQUAL(1, calls);
  TEST_ASSERT_TRUE(power::fell());
  TEST_ASSERT_FALSE(power::fell());
  TEST_ASSERT_TRUE(power::low());
  native::set_supply_mv(2500);
  TEST_ASSERT_FALSE(power::fell());
  TEST_ASSERT_EQUAL(1, calls);
}

static void test_the_next_fall_is_told_once_the_supply_was_back() {
  power::warn(2800, [] { ++calls; });
  native::set_supply_mv(2700);
  TEST_ASSERT_TRUE(power::fell());
  native::advance_ms(5000);
  TEST_ASSERT_FALSE(power::fell());      // still low
  TEST_ASSERT_TRUE(power::low());
  native::set_supply_mv(3300);
  native::advance_ms(999);
  TEST_ASSERT_FALSE(power::fell());      // looks once a second
  TEST_ASSERT_TRUE(power::low());
  native::advance_ms(1);
  TEST_ASSERT_FALSE(power::fell());
  TEST_ASSERT_FALSE(power::low());
  native::set_supply_mv(2700);
  TEST_ASSERT_TRUE(power::fell());
  TEST_ASSERT_EQUAL(2, calls);
}

static void test_low_already_is_told_at_once() {
  native::set_supply_mv(2400);
  power::warn(2800, [] { ++calls; });
  TEST_ASSERT_EQUAL(1, calls);
  TEST_ASSERT_TRUE(power::fell());
}

static void test_no_such_level() {
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(power::warn(3001)));
  TEST_ASSERT_EQUAL_UINT32(0, power::level_mv());
  native::set_supply_mv(1000);
  TEST_ASSERT_FALSE(power::fell());
  TEST_ASSERT_FALSE(power::low());
}

static void test_off_is_quiet() {
  power::warn(2800, [] { ++calls; });
  power::off();
  native::set_supply_mv(2000);
  TEST_ASSERT_EQUAL(0, calls);
  TEST_ASSERT_FALSE(power::fell());
  TEST_ASSERT_EQUAL_UINT32(0, power::level_mv());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_fall_is_told_once);
  RUN_TEST(test_the_next_fall_is_told_once_the_supply_was_back);
  RUN_TEST(test_low_already_is_told_at_once);
  RUN_TEST(test_no_such_level);
  RUN_TEST(test_off_is_quiet);
  return UNITY_END();
}
