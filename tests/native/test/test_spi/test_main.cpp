// SPI on the native backend: chip select, write-then-read, full duplex, replay checking.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;
vr::Spi spi{{2, 18, 23, 19}};  // port, SCK, MOSI, MISO
vr::SpiDevice flash{spi, 5, vr::mhz(10), vr::SpiMode0};
vr::SpiDevice adc{spi, 4, vr::mhz(1), vr::SpiMode1};

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_write_then_read_jedec_id() {
  TEST_ASSERT_TRUE(native::script_load("S 05 9F > EF 40 18   # JEDEC ID of a W25Q128\n"));
  uint8_t cmd = 0x9F, id[3] = {};
  TEST_ASSERT_EQUAL(vr::Err::Ok, flash.write_read(&cmd, 1, id, 3));
  TEST_ASSERT_EQUAL_HEX8(0xEF, id[0]);
  TEST_ASSERT_EQUAL_HEX8(0x18, id[2]);
  TEST_ASSERT_TRUE(native::pin_configured(5));
  TEST_ASSERT_TRUE(native::pin_level(5));  // CS back high
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

static void test_write_only_and_read_only() {
  native::script_load("S 05 06\nS 04 > 12 34\n");
  uint8_t wren = 0x06, v[2];
  TEST_ASSERT_EQUAL(vr::Err::Ok, flash.write(&wren, 1));
  TEST_ASSERT_EQUAL(vr::Err::Ok, adc.read(v, 2));
  TEST_ASSERT_EQUAL_HEX8(0x34, v[1]);
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
  TEST_ASSERT_EQUAL_STRING("S 05 06\nS 04 > ?2\n", native::trace());
}

static void test_full_duplex() {
  native::script_load("X 04 01 80 00 > 00 02 FF\n");  // MCP3008 channel 0
  uint8_t tx[3] = {0x01, 0x80, 0x00}, rx[3] = {};
  TEST_ASSERT_EQUAL(vr::Err::Ok, adc.exchange(tx, rx, 3));
  TEST_ASSERT_EQUAL(0x2FF, (rx[1] & 3) << 8 | rx[2]);
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

static void test_wrong_chip_select_is_reported() {
  native::script_load("S 05 9F > EF 40 18\n");
  uint8_t cmd = 0x9F, id[3];
  TEST_ASSERT_EQUAL(vr::Err::Invalid, adc.write_read(&cmd, 1, id, 3));
  TEST_ASSERT_EQUAL_STRING("script line 1: expected S 05 9F > ?3, got S 04 9F > ?3",
                           native::script_error());
}

static void test_parse_rules() {
  TEST_ASSERT_FALSE(native::script_load("X 04 01 02 > 0A\n"));
  TEST_ASSERT_EQUAL_STRING("script line 1: X line sends and receives the same length",
                           native::script_error());
  TEST_ASSERT_FALSE(native::script_load("X 04 01\n"));
  TEST_ASSERT_TRUE(native::script_load("S FE 00\n"));  // any pin id, not only 7-bit
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_write_then_read_jedec_id);
  RUN_TEST(test_write_only_and_read_only);
  RUN_TEST(test_full_duplex);
  RUN_TEST(test_wrong_chip_select_is_reported);
  RUN_TEST(test_parse_rules);
  return UNITY_END();
}
