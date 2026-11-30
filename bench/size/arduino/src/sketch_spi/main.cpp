// Size benchmark: examples/arduino_spi/src/app.cpp on the stock Arduino core. Only the Verino bus binding
// (pins.h, the vr:: bus and VR_ARDUINO_*) is removed: the core's default Wire/SPI pins are the same pins.
// Unchanged Adafruit MAX31855 library on Verino: a sketch (setup/loop) reads a K thermocouple through a
// MAX31855 on SPI every second and prints the thermocouple and cold-junction temperatures, or the fault.
// SPI is a vr::Spi bus (pins in boards/<env>/pins.h); the library drives chip select itself.
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_MAX31855.h>

Adafruit_MAX31855 thermo(TC_CS, &SPI);

void setup() {
  Serial.begin(115200);
  if (!thermo.begin()) Serial.println(F("MAX31855 not found"));
  Serial.println(F("arduino_spi ready"));
}

void loop() {
  double c = thermo.readCelsius();
  if (isnan(c)) {
    Serial.print(F("fault "));
    Serial.println(thermo.readError());
  } else {
    Serial.print(F("TC "));
    Serial.print(c, 2);
    Serial.print(F(" C  internal "));
    Serial.print(thermo.readInternal(), 2);
    Serial.println(F(" C"));
  }
  delay(1000);
}
