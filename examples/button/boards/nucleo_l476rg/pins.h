// Written by hand: the board's own LED and button, which the pin solver keeps for them.
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::PinId LED = 0 * 16 + 5;       // PA5 (LD2 or LD4), output
constexpr vr::PinId BUTTON = 2 * 16 + 13;   // PC13 (B1, pulled up), input_pull
}  // namespace pins
