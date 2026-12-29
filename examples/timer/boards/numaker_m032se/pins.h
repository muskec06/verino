// Hand-written for the NuMaker-M032SE (PinId = port * 16 + pin; LED from the board's user manual rev 1.00).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::PinId LED = 30;   // PB14, red LED (on when low)
}  // namespace pins
