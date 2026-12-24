// Wall-clock time on chips whose millis() has 32 bits: Unix milliseconds at a tick. Each read moves the pair on, so the clock stays
// right for as long as it is read once in 49 days, however long ago it was set.
#pragma once
#include <stdint.h>

namespace verino::detail {

class WallClock {   // the caller keeps interrupts off
 public:
  void set(int64_t unix_ms, uint32_t now) { ms_ = unix_ms; tick_ = now; }
  int64_t read(uint32_t now) {   // 0: not set
    if (!ms_) return 0;
    ms_ += uint32_t(now - tick_);
    tick_ = now;
    return ms_;
  }
 private:
  int64_t ms_ = 0;
  uint32_t tick_ = 0;
};

}  // namespace verino::detail
