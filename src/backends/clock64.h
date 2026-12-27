// vr::millis64() and vr::micros64() on chips whose millis() and micros() have 32 bits. Each read adds what passed since the read before it.
// Milliseconds are right with one read in 49.7 days. Microseconds take the turns of micros() (one in 71.6 minutes) from the milliseconds
// that passed, so they need no more reads than that.
#pragma once
#include <stdint.h>

namespace verino::detail {

class Clock64 {   // the caller keeps interrupts off
 public:
  uint64_t ms(uint32_t now_ms) { return ms_ += uint32_t(now_ms - uint32_t(ms_)); }
  uint64_t us(uint32_t now_ms, uint32_t now_us) {
    const uint64_t m = ms(now_ms), near = us_ + (m - us_ms_) * 1000u;   // a few ms from the truth at most
    us_ = near + uint64_t(int64_t(int32_t(now_us - uint32_t(near))));   // the count nearest to it that ends in now_us
    us_ms_ = m;
    return us_;
  }
 private:
  uint64_t ms_ = 0, us_ = 0, us_ms_ = 0;
};

}  // namespace verino::detail
