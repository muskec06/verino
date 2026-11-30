// The Arduino layer's core functions on the native backend: attachInterrupt, noInterrupts, yield, analogRead.
#include <unity.h>
#include <Arduino.h>
#include <verino_native.h>

namespace native = vr::native;

void setUp() { native::log_quiet(true); }
void tearDown() {}

static volatile int edges = 0;
static void count() { ++edges; }

static void test_attach_interrupt_modes() {
  pinMode(4, INPUT_PULLUP);
  edges = 0;
  attachInterrupt(digitalPinToInterrupt(4), count, FALLING);
  native::drive(4, false);
  native::drive(4, true);
  TEST_ASSERT_EQUAL(1, edges);
  attachInterrupt(digitalPinToInterrupt(4), count, CHANGE);
  native::drive(4, false);
  native::drive(4, true);
  TEST_ASSERT_EQUAL(3, edges);
  detachInterrupt(digitalPinToInterrupt(4));
  native::drive(4, false);
  TEST_ASSERT_EQUAL(3, edges);
}

static void test_no_interrupts_holds_edges_back() {
  pinMode(5, INPUT_PULLUP);
  edges = 0;
  attachInterrupt(5, count, FALLING);
  noInterrupts();
  noInterrupts();                  // not nested, as in Arduino
  native::drive(5, false);
  TEST_ASSERT_EQUAL(0, edges);     // held back
  interrupts();
  TEST_ASSERT_EQUAL(1, edges);     // delivered when interrupts are on again
  interrupts();
  yield();
}

static void test_analog_write() {
  analogWrite(9, 128);
  TEST_ASSERT_EQUAL_UINT32(1000, native::pwm_hz(9));
  TEST_ASSERT_EQUAL_UINT16(502, native::pwm_duty_permille(9));   // 128/255
  analogWrite(9, 300);                                             // clipped to 255
  TEST_ASSERT_EQUAL_UINT16(1000, native::pwm_duty_permille(9));
  analogWriteResolution(10);
  analogWrite(9, 256);                                             // 256/1023
  TEST_ASSERT_EQUAL_UINT16(250, native::pwm_duty_permille(9));
  analogWrite(9, -5);
  TEST_ASSERT_EQUAL_UINT16(0, native::pwm_duty_permille(9));
  analogWriteResolution(8);
}

static void test_tone() {
  tone(12, 440);
  TEST_ASSERT_EQUAL_UINT32(440, native::pwm_hz(12));
  TEST_ASSERT_EQUAL_UINT16(500, native::pwm_duty_permille(12));
  noTone(12);
  TEST_ASSERT_EQUAL_UINT16(0, native::pwm_duty_permille(12));
  tone(12, 880, 100);   // ends at the next delay/millis after 100 ms
  TEST_ASSERT_EQUAL_UINT32(880, native::pwm_hz(12));
  delay(50);
  TEST_ASSERT_EQUAL_UINT16(500, native::pwm_duty_permille(12));
  delay(60);
  TEST_ASSERT_EQUAL_UINT16(0, native::pwm_duty_permille(12));
  tone(12, 0);          // 0 Hz: silence, as Arduino
  TEST_ASSERT_EQUAL_UINT16(0, native::pwm_duty_permille(12));
}

static void test_analog_read() {
  native::analog_set_mv(3, 1650);                     // half of 3.3 V: raw 2048 of 4095
  TEST_ASSERT_EQUAL_INT(512, analogRead(3));          // 10 bit by default, as on AVR
  analogReadResolution(12);
  TEST_ASSERT_EQUAL_INT(2048, analogRead(3));
  analogReadResolution(16);
  TEST_ASSERT_EQUAL_INT(2048 << 4, analogRead(3));
  analogReadResolution(10);
  native::analog_set_mv(3, 3300);
  TEST_ASSERT_EQUAL_INT(1023, analogRead(3));         // rounding never passes the top
  native::analog_unavailable(3, true);
  TEST_ASSERT_EQUAL_INT(-1, analogRead(3));           // a failed conversion
  native::analog_unavailable(3, false);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_attach_interrupt_modes);
  RUN_TEST(test_no_interrupts_holds_edges_back);
  RUN_TEST(test_analog_write);
  RUN_TEST(test_tone);
  RUN_TEST(test_analog_read);
  return UNITY_END();
}
