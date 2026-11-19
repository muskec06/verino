// Internal to the STM32 backends: one record per EXTI line. Apache-2.0.
// STM32 has 16 EXTI lines shared by all ports (PA0, PB0, PC0... are all line 0), so only one
// pin per line can interrupt. A pin may have both edges; the level after the edge tells
// which one fired.
#pragma once
#include "verino.h"

namespace verino::stm32 {

struct ExtiLine {
  PinId owner = kNoPin;
  Pin::Callback fall = nullptr, rise = nullptr;
  void* fall_ctx = nullptr;
  void* rise_ctx = nullptr;
};

// Records cb for the edge; false and a log line when another pin already owns the line.
inline bool exti_claim(ExtiLine& l, PinId id, Pin::Callback cb, void* ctx, uint8_t edge) {
  if (l.owner != kNoPin && l.owner != id) {
    log::error("EXTI%u: P%c%u already uses this line, P%c%u gets no interrupt", unsigned(id & 15),
               char('A' + (l.owner >> 4)), unsigned(l.owner & 15), char('A' + (id >> 4)), unsigned(id & 15));
    return false;
  }
  l.owner = id;
  if (edge) { l.rise = cb; l.rise_ctx = ctx; }
  else { l.fall = cb; l.fall_ctx = ctx; }
  return true;
}

// Called from the line's interrupt with the pin level after the edge.
inline void exti_dispatch(const ExtiLine& l, bool level) {
  if (l.fall && l.rise) {
    if (level) l.rise(l.rise_ctx);
    else l.fall(l.fall_ctx);
  } else if (l.rise) {
    l.rise(l.rise_ctx);
  } else if (l.fall) {
    l.fall(l.fall_ctx);
  }
}

}  // namespace verino::stm32
