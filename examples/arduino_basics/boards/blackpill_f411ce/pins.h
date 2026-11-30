#pragma once
#include <verino.h>
// Arduino pin numbers are Verino PinIds (port * 16 + pin on STM32).
constexpr uint8_t POT_PIN = PA1;      // ADC1_IN1
constexpr uint8_t LED_PIN = PB10;     // TIM2_CH3: an LED + 330 ohm to GND (PC13 has no timer)
constexpr uint8_t BUTTON_PIN = PA0;   // KEY, to GND
constexpr uint8_t BUZZER_PIN = PB6;   // TIM4_CH1: a passive buzzer
