// Hand-written for the MIMXRT1064-EVK in Renode: FlexCAN1 on GPIO1_IO24 (TX) and IO25 (RX), two pads that carry
// it (chipdata/nxp).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::CanBus CAN{1, 24, 25};
}  // namespace pins
