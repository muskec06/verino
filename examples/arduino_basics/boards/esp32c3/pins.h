#pragma once
#include <verino.h>
// Arduino pin numbers are GPIO numbers on ESP32-C3.
constexpr uint8_t POT_PIN = 3;        // ADC1_CH3
constexpr uint8_t LED_PIN = 2;        // LEDC
constexpr uint8_t BUTTON_PIN = 0;     // a button to GND
constexpr uint8_t BUZZER_PIN = 6;     // LEDC: a passive buzzer (GPIO18/19 are the C3's USB pins)
