#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{1, 3 * 16 + 1, 3 * 16 + 0};   // FDCAN1 through a transceiver: TX=PD1, RX=PD0 (Zio connector CN9)
}  // namespace pins
