#pragma once
#include <verino.h>
// Arduino pin numbers are GPIO numbers on ESP32.
constexpr uint8_t POT_PIN = 34;       // ADC1_CH6, input only
constexpr uint8_t LED_PIN = 2;        // LEDC
constexpr uint8_t BUTTON_PIN = 0;     // BOOT, to GND
constexpr uint8_t BUZZER_PIN = 18;    // LEDC: a passive buzzer
