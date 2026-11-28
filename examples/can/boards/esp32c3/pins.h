// Pins of the can example on an ESP32-C3-DevKitM-1 (written by hand; TWAI through the GPIO matrix)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{0, 4, 5};   // TWAI TX=GPIO4 -> transceiver TXD, RX=GPIO5 <- RXD
}  // namespace pins
