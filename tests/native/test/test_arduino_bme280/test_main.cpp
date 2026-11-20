// The Arduino layer with the unchanged Adafruit BME280 library (2.3.0, BusIO 1.17.4, Unified Sensor
// 1.1.15): begin() and the readings over Wire, against a register-file device holding the calibration
// and raw values of the independent model in verino-drivers (tests/models/bme280.py), and the same
// chip over SPI through BusIO, driven by a replay script.
#include <unity.h>
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_BME280.h>
#include <verino_native.h>

namespace native = vr::native;

vr::I2c i2c{vr::I2cBus{0, 21, 22}};
VR_ARDUINO_WIRE(i2c);
vr::Spi spi{vr::SpiBus{0, 18, 23, 19}};
VR_ARDUINO_SPI(spi);

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

// From tests/models/bme280.py: calibration at 0x88 (26 bytes) and 0xE1 (7), raw data at 0xF7 (8).
static const uint8_t kCal88[] = {0x70, 0x6B, 0x43, 0x67, 0x18, 0xFC, 0x7D, 0x8E, 0x43, 0xD6, 0xD0, 0x0B, 0x27,
                                 0x0B, 0x8C, 0x00, 0xF9, 0xFF, 0x8C, 0x3C, 0xF8, 0xC6, 0x70, 0x17, 0x00, 0x4B};
static const uint8_t kCalE1[] = {0x6A, 0x01, 0x00, 0x13, 0x29, 0x03, 0x1E};
static const uint8_t kDataF7[] = {0x65, 0x5A, 0xC0, 0x7E, 0xED, 0x00, 0x75, 0x30};
// Model (double-precision datasheet formulas): T = 25.0825 C, P = 100653.27 Pa, H = 55.0007 %.
// Adafruit uses the integer formulas, so the checks allow their rounding.

static uint8_t* load_chip(uint8_t addr) {
  uint8_t* r = native::i2c_device(addr);
  r[0xD0] = 0x60;   // chip id
  memcpy(r + 0x88, kCal88, sizeof kCal88);
  memcpy(r + 0xE1, kCalE1, sizeof kCalE1);
  memcpy(r + 0xF7, kDataF7, sizeof kDataF7);
  return r;
}

static void test_bme280_over_wire() {
  uint8_t* r = load_chip(0x76);
  Adafruit_BME280 bme;
  TEST_ASSERT_TRUE(bme.begin(0x76, &Wire));
  TEST_ASSERT_EQUAL_HEX8(0x60, bme.sensorID());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0825f, bme.readTemperature());
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 100653.27f, bme.readPressure());
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 55.0007f, bme.readHumidity());
  // begin() wrote the soft reset and the default sampling (ctrl_hum before ctrl_meas, as required).
  TEST_ASSERT_EQUAL_HEX8(0xB6, r[0xE0]);
  TEST_ASSERT_EQUAL_HEX8(0x05, r[0xF2]);   // humidity x16
  TEST_ASSERT_EQUAL_HEX8(0xB7, r[0xF4]);   // temperature x16, pressure x16, normal mode
}

static void test_absent_chip_fails_cleanly() {
  Adafruit_BME280 bme;
  TEST_ASSERT_FALSE(bme.begin(0x77, &Wire));   // nothing at 0x77: NACK, begin() says no
}

static void test_serial_prints_like_arduino() {
  Serial.print(F("T="));
  Serial.print(25.0825, 2);
  Serial.print(' ');
  Serial.print(255, HEX);
  Serial.print(' ');
  Serial.print(-42);
  Serial.println();
  TEST_ASSERT_EQUAL_STRING("T=25.08 FF -42\r\n", native::log_text());
}

static void test_spi_transfer_leaves_cs_to_the_library() {
  // BusIO drives CS (pin 5) with digitalWrite; the transfer goes to the device whose CS is low.
  TEST_ASSERT_TRUE(native::script_load("X 05 D0 00 > 00 60\n"));
  pinMode(5, OUTPUT);
  digitalWrite(5, HIGH);
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(5, LOW);
  uint8_t buf[2] = {0xD0, 0x00};
  SPI.transfer(buf, 2);
  digitalWrite(5, HIGH);
  SPI.endTransaction();
  TEST_ASSERT_EQUAL_HEX8(0x60, buf[1]);
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

static void test_lsb_first_is_reversed_in_software() {
  TEST_ASSERT_TRUE(native::script_load("X 05 80 > 01\n"));   // 0x01 LSB first is 0x80 on the wire
  digitalWrite(5, LOW);
  SPI.beginTransaction(SPISettings(1000000, LSBFIRST, SPI_MODE0));
  uint8_t got = SPI.transfer(0x01);
  digitalWrite(5, HIGH);
  TEST_ASSERT_EQUAL_HEX8(0x80, got);   // 0x01 on the wire, read LSB first
  TEST_ASSERT_TRUE_MESSAGE(native::script_done(), native::script_error());
}

static void test_arduino_helpers() {
  TEST_ASSERT_EQUAL(3, min(3, 7u));
  TEST_ASSERT_EQUAL(50, map(5, 0, 10, 0, 100));
  TEST_ASSERT_EQUAL(10, constrain(12, 0, 10));
  pinMode(7, INPUT_PULLUP);
  TEST_ASSERT_EQUAL(HIGH, digitalRead(7));
  native::drive(7, false);
  TEST_ASSERT_EQUAL(LOW, digitalRead(7));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_bme280_over_wire);
  RUN_TEST(test_absent_chip_fails_cleanly);
  RUN_TEST(test_serial_prints_like_arduino);
  RUN_TEST(test_spi_transfer_leaves_cs_to_the_library);
  RUN_TEST(test_lsb_first_is_reversed_in_software);
  RUN_TEST(test_arduino_helpers);
  return UNITY_END();
}
