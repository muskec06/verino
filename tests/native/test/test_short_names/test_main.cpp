// `using namespace vr;` in an application, with the C library's log() and sleep() in sight.
#include <unity.h>
#include <verino_native.h>
#include "../../../short_names/include/short_names.h"

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_short_names_do_what_the_long_ones_do() {
  led.begin(); btn.begin(); dim.begin(); tick.begin();
  const uint32_t t0 = vr::millis();
  TEST_ASSERT_EQUAL_UINT32(1, short_names_once());
  TEST_ASSERT_EQUAL_UINT32(2, short_names_once());
  TEST_ASSERT_GREATER_OR_EQUAL_UINT32(50, vr::millis() - t0);   // twice 5 ms and 20 ms of light sleep
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_short_names_do_what_the_long_ones_do);
  return UNITY_END();
}
