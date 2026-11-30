// Size benchmark: examples/arduino_rtc/src/app.cpp on the stock Arduino core. Only the Verino bus binding
// (pins.h, the vr:: bus and VR_ARDUINO_*) is removed: the core's default Wire/SPI pins are the same pins.
// Unchanged Adafruit RTClib on Verino: a sketch (setup/loop) sets a DS3231 when it reports a power loss, then
// prints the date, time and the chip's temperature every second. Wire is a vr::I2c bus (pins in
// boards/<env>/pins.h).
#include <Arduino.h>
#include <Wire.h>
#include <RTClib.h>

RTC_DS3231 rtc;

void setup() {
  Serial.begin(115200);
  if (!rtc.begin(&Wire)) {
    Serial.println(F("no DS3231"));
    for (;;) delay(1000);
  }
  if (rtc.lostPower()) {
    Serial.println(F("RTC lost power, setting the time"));
    rtc.adjust(DateTime(2026, 11, 30, 23, 59, 57));   // a fixed time so the output can be checked
  }
  Serial.println(F("arduino_rtc ready"));
}

void loop() {
  char buf[] = "YYYY-MM-DD hh:mm:ss";
  DateTime now = rtc.now();
  Serial.print(now.toString(buf));
  Serial.print(F("  "));
  Serial.print(rtc.getTemperature(), 2);
  Serial.println(F(" C"));
  delay(1000);
}
