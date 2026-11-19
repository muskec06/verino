// Size benchmark: the weather-station app (BME280, SSD1306, button IRQ, LED, serial log)
// written the usual Arduino way with the Adafruit libraries. Same behaviour as examples/weather.
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_BME280.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDR 0x3C
#define BME_ADDR 0x76
#ifndef LED_PIN
#define LED_PIN PC13
#endif
#ifndef BTN_PIN
#define BTN_PIN PA0
#endif

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_BME280 bme;

volatile bool btnPressed = false;
unsigned long lastRead = 0;
unsigned long lastBlink = 0;
int page = 0;

void onButton() { btnPressed = true; }

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BTN_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(BTN_PIN), onButton, FALLING);
  Wire.begin();

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println(F("SSD1306 not found"));
    for (;;);
  }
  if (!bme.begin(BME_ADDR, &Wire)) {
    Serial.println(F("BME280 not found"));
    for (;;);
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.display();
}

void loop() {
  unsigned long now = millis();

  if (btnPressed) {
    btnPressed = false;
    page = (page + 1) % 2;
    Serial.print("button: page ");
    Serial.println(page);
  }

  if (now - lastBlink >= 500) {
    lastBlink = now;
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
  }

  if (now - lastRead >= 1000) {
    lastRead = now;
    float t = bme.readTemperature();
    float h = bme.readHumidity();
    float p = bme.readPressure() / 100.0F;

    Serial.print("T: ");
    Serial.print(t, 1);
    Serial.print(" C  H: ");
    Serial.print(h, 0);
    Serial.print(" %  P: ");
    Serial.print(p, 1);
    Serial.println(" hPa");

    display.clearDisplay();
    display.setCursor(0, 0);
    if (page == 0) {
      display.setTextSize(2);
      display.print(t, 1);
      display.println(" C");
      display.print(h, 0);
      display.println(" %");
    } else {
      display.setTextSize(1);
      display.print("Pressure: ");
      display.print(p, 1);
      display.println(" hPa");
    }
    display.display();
  }
}
