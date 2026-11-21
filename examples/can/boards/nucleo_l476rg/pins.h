// Pins of the can example on a Nucleo-L476RG (written by hand): CAN1 AF9 on PB9/PB8 (header CN10), as on the
// Nucleo-F446RE
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{1, 1 * 16 + 9, 1 * 16 + 8};   // CAN1: TX=PB9 -> transceiver TXD, RX=PB8 <- RXD
}  // namespace pins
