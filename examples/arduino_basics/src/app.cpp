// A classic Arduino sketch, built unchanged on Verino through the Arduino layer (custom_verino_arduino = yes):
// setup() and loop(), no VR_APP(). The pot sets the LED's brightness, a press of the button (interrupt) beeps
// for 300 ms and counts, and once a second the sketch prints what it reads. Pins: boards/<env>/pins.h.
#include <Arduino.h>
#include "pins.h"

volatile unsigned presses = 0;
unsigned shown = 0;
unsigned long last = 0;

void onPress() { presses = presses + 1; }

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), onPress, FALLING);
  Serial.println(F("arduino_basics ready"));
}

void loop() {
  int pot = analogRead(POT_PIN);   // 0..1023
  analogWrite(LED_PIN, pot / 4);   // 0..255
  if (presses != shown) {
    shown = presses;
    tone(BUZZER_PIN, 2000, 300);
    Serial.print(F("button "));
    Serial.println(shown);
  }
  if (millis() - last >= 1000) {
    last = millis();
    Serial.print(F("pot "));
    Serial.print(pot);
    Serial.print(F(" led "));
    Serial.println(pot / 4);
  }
  delay(10);
}
