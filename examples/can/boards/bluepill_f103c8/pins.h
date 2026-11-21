// Pins of the can example on a Blue Pill (STM32F103C8; written by hand). PA11/PA12 carry the board's USB
// connector, so CAN1 goes to PB9/PB8 (AFIO CAN remap 2, picked by Verino from the pins).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{1, 1 * 16 + 9, 1 * 16 + 8};   // CAN1: TX=PB9 -> transceiver TXD, RX=PB8 <- RXD
}  // namespace pins
