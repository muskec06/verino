// VR_I2C_TRACE (env native_trace): the trace of a replayed session is the replay script again.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <string>

namespace native = vr::native;
vr::I2c bus{{0, 21, 22}};

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static std::string traced_lines() {
  std::string out, log = native::log_text();
  size_t pos = 0;
  while ((pos = log.find("[I] VR_I2C", pos)) != std::string::npos) {
    size_t end = log.find('\n', pos);
    std::string line = log.substr(pos + 4, end - pos - 4);   // without "[I] "
    if (line.rfind("VR_I2C+ ", 0) == 0) out.back() = ' ', out += line.substr(8) + "\n";
    else out += line.substr(7) + "\n";
    pos = end;
  }
  return out;
}

static void test_trace_is_a_replay_script() {
  const char* script =
      "W 76 F4 27\n"
      "R 76 D0 > 60\n"
      "R 38 > 1C 66 66 93 80 00 A2\n"
      "W 3C 00 AE D5 80 A8 3F D3 00 40 8D 14 20 00 A1 C8 DA 12 81 CF D9 F1 DB 40 A4 A6 AF 21 00 7F 22 00 07 00 00 01\n"
      "R 76 F7 > ?8 = nack\n"
      "W 50 00 = timeout\n";
  native::script_load(script);
  vr::I2cDevice bme{bus, 0x76}, aht{bus, 0x38}, oled{bus, 0x3C}, eeprom{bus, 0x50};
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(bme.write_reg(0xF4, 0x27)));
  uint8_t id = 0, b[8];
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(bme.read_reg(0xD0, &id, 1)));
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(aht.read(b, 7)));
  const uint8_t init[] = {0x00, 0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8,
                          0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF, 0x21, 0x00, 0x7F,
                          0x22, 0x00, 0x07, 0x00, 0x00, 0x01};
  TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(oled.write(init, sizeof init)));
  TEST_ASSERT_EQUAL(int(vr::Err::Nack), int(bme.read_reg(0xF7, b, 8)));
  const uint8_t z = 0;
  TEST_ASSERT_EQUAL(int(vr::Err::Timeout), int(eeprom.write(&z, 1)));
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
  TEST_ASSERT_EQUAL_STRING(script, traced_lines().c_str());
  TEST_ASSERT_NOT_EQUAL(std::string::npos, std::string(native::log_text()).find("VR_I2C+ "));   // the long write was cut
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_trace_is_a_replay_script);
  return UNITY_END();
}
