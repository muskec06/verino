// An unchanged Arduino library on Verino: Adafruit BME280 (with BusIO and Unified Sensor) talks to the
// sensor through Wire, which the Arduino layer maps onto a vr::I2c bus; Serial prints on the Verino
// log console. Wiring: BME280 on I2C_MAIN at 0x76 (0x77 when SDO is high).
#include <verino.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include "pins.h"

vr::I2c i2c{pins::I2C_MAIN};
VR_ARDUINO_WIRE(i2c);   // Wire is this bus
Adafruit_BME280 bme;

VR_APP() {
  if (!bme.begin(0x76, &Wire) && !bme.begin(0x77, &Wire))
    vr::log::fatal("no BME280 at 0x76 or 0x77");
  for (;;) {
    Serial.print(F("T: "));
    Serial.print(bme.readTemperature(), 1);
    Serial.print(F(" C  H: "));
    Serial.print(bme.readHumidity(), 0);
    Serial.print(F(" %  P: "));
    Serial.print(bme.readPressure() / 100.0F, 1);
    Serial.println(F(" hPa"));
    delay(2000);
  }
}
