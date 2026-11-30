// Size benchmark: examples/arduino_oled/src/app.cpp on the stock Arduino core. Only the Verino bus binding
// (pins.h, the vr:: bus and VR_ARDUINO_*) is removed: the core's default Wire/SPI pins are the same pins.
// Unchanged Adafruit SSD1306 + Adafruit GFX on Verino: a sketch (setup/loop) draws a counter, a bar that
// follows millis() and a frame on a 128x64 SSD1306 at 0x3C, and prints each frame number on Serial.
// Wire is a vr::I2c bus (pins in boards/<env>/pins.h).
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

Adafruit_SSD1306 display(128, 64, &Wire, -1);
unsigned frame = 0;

void setup() {
  Serial.begin(115200);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("no SSD1306 at 0x3C"));
    for (;;) delay(1000);
  }
  Serial.println(F("arduino_oled ready"));
}

void loop() {
  ++frame;
  display.clearDisplay();
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(8, 8);
  display.print(F("Verino"));
  display.setTextSize(1);
  display.setCursor(8, 32);
  display.print(F("frame "));
  display.print(frame);
  display.fillRect(8, 48, int((millis() / 20) % 112), 8, SSD1306_WHITE);
  display.display();
  Serial.print(F("frame "));
  Serial.println(frame);
  delay(500);
}
