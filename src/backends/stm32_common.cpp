// Parts shared by both STM32 backends (stand-alone and CubeMX mode). Apache-2.0.
#if defined(USE_HAL_DRIVER)
#include "verino.h"
#include "vr_hal.h"

#include <sys/time.h>

namespace verino {
NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) __enable_irq();  // nested: only the outermost lock turns interrupts back on
}

// Wall-clock time (set by vr::net::sync_time over SNTP): Unix milliseconds at a HAL tick. Good for 49 days
// after the last sync (the tick is 32-bit); vr::net queries again every hour.
namespace detail {
namespace {
int64_t g_wall_ms = 0;
uint32_t g_wall_tick = 0;
}  // namespace
void set_wall_clock_ms(int64_t unix_ms) {
  NoIrq lock;
  g_wall_ms = unix_ms;
  g_wall_tick = HAL_GetTick();
}
int64_t wall_clock_ms() {
  NoIrq lock;
  return g_wall_ms ? g_wall_ms + int64_t(HAL_GetTick() - g_wall_tick) : 0;
}
}  // namespace detail
}  // namespace verino

// newlib's time() and gettimeofday() end here: 1970 until the clock is set.
extern "C" int _gettimeofday(struct timeval* tv, void*) {
  if (tv) {
    const int64_t ms = verino::detail::wall_clock_ms();
    tv->tv_sec = time_t(ms / 1000);
    tv->tv_usec = suseconds_t((ms % 1000) * 1000);
  }
  return 0;
}
#endif
