// CAN example pins, Nucleo-G474RE.
#pragma once
#include <verino.h>

namespace pins {
constexpr vr::CanBus CAN{1, 12, 11};   // FDCAN1: TX=PA12 -> transceiver TXD, RX=PA11 <- RXD (PB8 and PB9 carry I2C1)
}  // namespace pins
