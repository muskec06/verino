// Size benchmark baseline: the smallest Arduino program that does something (LED blink).
#include <Arduino.h>
void setup() { pinMode(LED_PIN, OUTPUT); }
void loop() { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(500); }
