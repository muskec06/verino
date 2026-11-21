// Pins of the can example on a Nucleo-F446RE (written by hand; CAN1 AF9 on PA12/PA11, header CN10)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{1, 0 * 16 + 12, 0 * 16 + 11};   // CAN1: TX=PA12 -> transceiver TXD, RX=PA11 <- RXD
}  // namespace pins
