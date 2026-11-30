// AVR's <util/delay.h> for libraries that include it on every chip that is not ARM (Adafruit SSD1306 does so
// unless ESP32 is defined, which ESP-IDF does not define): busy waits on Verino's delays.
#pragma once
#include "../Arduino.h"
#define _delay_ms(ms) delay(ms)
#define _delay_us(us) delayMicroseconds(us)
