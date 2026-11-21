// Pins of the can example on an ESP32-DevKitC (written by hand; TWAI through the GPIO matrix)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{0, 21, 22};   // TWAI TX=GPIO21 -> transceiver TXD, RX=GPIO22 <- RXD
}  // namespace pins
