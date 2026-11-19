// Parts shared by both STM32 backends (stand-alone and CubeMX mode). Apache-2.0.
#if defined(USE_HAL_DRIVER)
#include "verino.h"
#include "vr_hal.h"

namespace verino {
NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) __enable_irq();  // nested: only the outermost lock turns interrupts back on
}
}  // namespace verino
#endif
