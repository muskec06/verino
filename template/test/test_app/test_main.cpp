// Host test example: runs on the PC with Verino's native backend (pio test -e native).
// Pattern: simulated time and pins, and I2C/SPI transactions replayed from a script, see
// verino_native.h. Test the decisions of the application, not the hardware.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;
vr::Pin led{2, vr::Output};

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_led_blinks_every_500_ms() {
  led.begin();
  vr::Every blink{500};
  int toggles = 0;
  for (int ms = 0; ms <= 2000; ++ms) {   // 500, 1000, 1500, 2000
    if (blink) { led.toggle(); ++toggles; }
    native::advance_ms(1);
  }
  TEST_ASSERT_EQUAL(4, toggles);
}

static void test_sensor_reply_from_a_script() {
  vr::I2c bus{{0, 21, 22}};
  vr::I2cDevice dev{bus, 0x76};
  native::script_load("R 76 D0 > 60\n");   // chip ID register of a BME280
  uint8_t id = 0;
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.read_reg(0xD0, &id, 1));
  TEST_ASSERT_EQUAL_HEX8(0x60, id);
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_led_blinks_every_500_ms);
  RUN_TEST(test_sensor_reply_from_a_script);
  return UNITY_END();
}
