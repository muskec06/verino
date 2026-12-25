// The native I2C bus replays a recorded transaction script.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include "../../../../src/backends/i2c_free.h"
#include <cstring>

namespace native = vr::native;
vr::I2c bus{{0, 21, 22}};
vr::I2cDevice dev{bus, 0x76};

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_empty_bus_nacks() {
  uint8_t b = 0;
  TEST_ASSERT_EQUAL(vr::Err::Nack, dev.read_reg(0xD0, &b, 1));
}

static void test_replay_in_order() {
  TEST_ASSERT_TRUE(native::script_load(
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
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
  TEST_ASSERT_EQUAL_STRING("R 76 D0 > ?1\nW 76 F4 27\nR 76 F7 > ?3\n", native::trace());
}

static void test_mismatch_is_reported_with_line() {
  native::script_load("W 76 F4 27\n");
  TEST_ASSERT_EQUAL(vr::Err::Invalid, dev.write_reg(0xF4, 0x25));
  TEST_ASSERT_FALSE(native::script_done());
  TEST_ASSERT_EQUAL_STRING("script line 1: expected W 76 F4 27, got W 76 F4 25",
                           native::script_error());
}

static void test_extra_and_missing_transactions() {
  native::script_load("W 76 01\nW 76 02\n");
  uint8_t one = 0x01;
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.write(&one, 1));
  TEST_ASSERT_FALSE(native::script_done());
  TEST_ASSERT_EQUAL_STRING("script line 2 was never used", native::script_error());

  native::reset();
  native::script_load("W 76 01\n");
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.write(&one, 1));
  TEST_ASSERT_EQUAL(vr::Err::Invalid, dev.write(&one, 1));
  TEST_ASSERT_NOT_NULL(std::strstr(native::script_error(), "after the script ended"));
}

static void test_scripted_errors() {
  native::script_load("W 3C 00 AE = nack\nR 76 D0 > 60 = timeout\nW 76 E0 B6 = busy\n");
  vr::I2cDevice oled{bus, 0x3C};
  uint8_t cmd[2] = {0x00, 0xAE}, id = 0;
  TEST_ASSERT_EQUAL(vr::Err::Nack, oled.write(cmd, 2));
  TEST_ASSERT_EQUAL(vr::Err::Timeout, dev.read_reg(0xD0, &id, 1));
  TEST_ASSERT_EQUAL(vr::Err::Busy, dev.write_reg(0xE0, 0xB6));
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

static void test_parse_errors() {
  TEST_ASSERT_FALSE(native::script_load("Q 76 00\n"));
  TEST_ASSERT_EQUAL_STRING("script line 1: starts with 'Q', expected W, R, S or X", native::script_error());
  TEST_ASSERT_FALSE(native::script_load("W 76 00\nR 76 D0\n"));
  TEST_ASSERT_EQUAL_STRING("script line 2: R line needs '> data'", native::script_error());
  TEST_ASSERT_FALSE(native::script_load("W 80 00\n"));
  TEST_ASSERT_FALSE(native::script_load("W 76 1FF\n"));
  TEST_ASSERT_FALSE(native::script_load("W 76 00 = maybe\n"));
}

static void test_read_without_register_address() {
  vr::I2c bus{{0, 21, 22}};
  vr::I2cDevice sht{bus, 0x44};
  native::script_load("W 44 FD\nR 44 > 66 66 93 80 00 A2\n");
  const uint8_t cmd = 0xFD;
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(sht.write(&cmd, 1)));
  uint8_t b[6] = {};
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(sht.read(b, 6)));
  TEST_ASSERT_EQUAL_HEX8(0x93, b[2]);
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
  TEST_ASSERT_EQUAL_STRING("W 44 FD\nR 44 > ?6\n", native::trace());
}

static void test_device_write_read_sends_then_reads() {
  // A 16-bit register read the way register maps describe it (INA219: pointer byte, then two bytes).
  TEST_ASSERT_TRUE(native::script_load("R 76 01 > 0B B8\n"));
  const uint8_t reg = 0x01;
  uint8_t b[2] = {};
  TEST_ASSERT_EQUAL(vr::Err::Ok, dev.write_read(&reg, 1, b, 2));
  TEST_ASSERT_EQUAL_HEX8(0x0B, b[0]);
  TEST_ASSERT_EQUAL_HEX8(0xB8, b[1]);
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

// A part on open-drain lines that holds SDA low for `left` more clocks.
struct Held {
  int left, clocks = 0, stops = 0;
  bool scl_ = true, sda_ = true;
  bool level() const { return sda_ && left <= 0; }
  void scl(bool high) {
    if (high && !scl_) { ++clocks; --left; }
    scl_ = high;
  }
  void sda(bool high) {
    if (scl_ && high && !sda_ && left <= 0) ++stops;
    sda_ = high;
  }
  bool sda_high() const { return level(); }
};

static void test_stuck_bus_gets_the_clocks_it_waits_for() {
  for (int n = 1; n <= 9; ++n) {   // UM10204 3.1.16: a byte and its acknowledge are nine clocks at most
    Held b{n};
    TEST_ASSERT_TRUE(vr::detail::free_i2c_bus(b));
    TEST_ASSERT_EQUAL(n + 1, b.clocks);   // and one for the STOP
    TEST_ASSERT_EQUAL(1, b.stops);
  }
}

static void test_shorted_bus_is_given_up() {
  Held b{1000};
  TEST_ASSERT_FALSE(vr::detail::free_i2c_bus(b));
  TEST_ASSERT_EQUAL(9, b.clocks);
}

static void test_the_slowest_part_sets_the_speed() {
  vr::I2c bus{{0, 1, 2}};
  TEST_ASSERT_EQUAL(400000, bus.hz());
  vr::I2cDevice slow{bus, 0x27}, fast{bus, 0x76};
  TEST_ASSERT_TRUE(slow.limit(vr::khz(100)) == vr::Err::Ok);
  TEST_ASSERT_TRUE(fast.limit(vr::mhz(1)) == vr::Err::Ok);   // never faster again
  TEST_ASSERT_EQUAL(100000, bus.hz());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_slowest_part_sets_the_speed);
  RUN_TEST(test_empty_bus_nacks);
  RUN_TEST(test_replay_in_order);
  RUN_TEST(test_mismatch_is_reported_with_line);
  RUN_TEST(test_extra_and_missing_transactions);
  RUN_TEST(test_scripted_errors);
  RUN_TEST(test_parse_errors);
  RUN_TEST(test_read_without_register_address);
  RUN_TEST(test_device_write_read_sends_then_reads);
  RUN_TEST(test_stuck_bus_gets_the_clocks_it_waits_for);
  RUN_TEST(test_shorted_bus_is_given_up);
  return UNITY_END();
}
