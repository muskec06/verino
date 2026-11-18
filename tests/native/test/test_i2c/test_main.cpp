// The native I2C bus replays a recorded transaction script.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <cstring>

namespace native = vr::native;
vr::I2c bus{0};
vr::I2cDevice dev{bus, 0x76};

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_empty_bus_nacks() {
  uint8_t b = 0;
  TEST_ASSERT_EQUAL(vr::Err::Nack, dev.read_reg(0xD0, &b, 1));
}

static void test_replay_in_order() {
  TEST_ASSERT_TRUE(native::i2c_load(
      "# chip id, then a config write\n"
      "R 76 D0 > 60\n"
      "W 76 F4 27   # normal mode\n"
      "\n"
      "R 76 F7 > ?3\n"));
  uint8_t id = 0, d[3] = {1, 2, 3};
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.read_reg(0xD0, &id, 1));
  TEST_ASSERT_EQUAL_HEX8(0x60, id);
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.write_reg(0xF4, 0x27));
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.read_reg(0xF7, d, 3));
  TEST_ASSERT_EQUAL_HEX8(0, d[0]);  // "?3" accepts the read and returns zeros
  TEST_ASSERT_TRUE_MESSAGE(native::i2c_done(), native::i2c_error());
  TEST_ASSERT_EQUAL_STRING("R 76 D0 > ?1\nW 76 F4 27\nR 76 F7 > ?3\n", native::i2c_trace());
}

static void test_mismatch_is_reported_with_line() {
  native::i2c_load("W 76 F4 27\n");
  TEST_ASSERT_EQUAL(vr::Err::Invalid, dev.write_reg(0xF4, 0x25));
  TEST_ASSERT_FALSE(native::i2c_done());
  TEST_ASSERT_EQUAL_STRING("I2C script line 1: expected W 76 F4 27, got W 76 F4 25",
                           native::i2c_error());
}

static void test_extra_and_missing_transactions() {
  native::i2c_load("W 76 01\nW 76 02\n");
  uint8_t one = 0x01;
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.write(&one, 1));
  TEST_ASSERT_FALSE(native::i2c_done());
  TEST_ASSERT_EQUAL_STRING("I2C script line 2 was never used", native::i2c_error());

  native::reset();
  native::i2c_load("W 76 01\n");
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.write(&one, 1));
  TEST_ASSERT_EQUAL(vr::Err::Invalid, dev.write(&one, 1));
  TEST_ASSERT_NOT_NULL(std::strstr(native::i2c_error(), "after the script ended"));
}

static void test_scripted_errors() {
  native::i2c_load("W 3C 00 AE = nack\nR 76 D0 > 60 = timeout\nW 76 E0 B6 = busy\n");
  vr::I2cDevice oled{bus, 0x3C};
  uint8_t cmd[2] = {0x00, 0xAE}, id = 0;
  TEST_ASSERT_EQUAL(vr::Err::Nack, oled.write(cmd, 2));
  TEST_ASSERT_EQUAL(vr::Err::Timeout, dev.read_reg(0xD0, &id, 1));
  TEST_ASSERT_EQUAL(vr::Err::Busy, dev.write_reg(0xE0, 0xB6));
  TEST_ASSERT_TRUE_MESSAGE(native::i2c_done(), native::i2c_error());
}

static void test_parse_errors() {
  TEST_ASSERT_FALSE(native::i2c_load("X 76 00\n"));
  TEST_ASSERT_EQUAL_STRING("I2C script line 1: starts with 'X', expected W or R", native::i2c_error());
  TEST_ASSERT_FALSE(native::i2c_load("W 76 00\nR 76 D0\n"));
  TEST_ASSERT_EQUAL_STRING("I2C script line 2: R line needs '> data'", native::i2c_error());
  TEST_ASSERT_FALSE(native::i2c_load("W 80 00\n"));
  TEST_ASSERT_FALSE(native::i2c_load("W 76 1FF\n"));
  TEST_ASSERT_FALSE(native::i2c_load("W 76 00 = maybe\n"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_bus_nacks);
  RUN_TEST(test_replay_in_order);
  RUN_TEST(test_mismatch_is_reported_with_line);
  RUN_TEST(test_extra_and_missing_transactions);
  RUN_TEST(test_scripted_errors);
  RUN_TEST(test_parse_errors);
  return UNITY_END();
}
