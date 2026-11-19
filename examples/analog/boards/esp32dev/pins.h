#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId POT = 34;     // ADC1_CH6, input only; ADC1 keeps working with Wi-Fi on
constexpr vr::PinId LED = 2;      // LEDC, any output pin
constexpr vr::PinId SERVO = 18;
}  // namespace pins
