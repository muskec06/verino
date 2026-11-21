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

// Start flags for vr::reset_reason() and vr::sleep::reason(): RCC->CSR at the first call, then cleared (RMVF),
// plus bit 0 (always 0 in CSR) for "woke from STANDBY" (PWR SBF, left for vr::sleep to clear).
uint32_t stm32_boot_flags() {
  static uint32_t flags = 0;
  static bool read = false;
  if (!read) {
    read = true;
    __HAL_RCC_PWR_CLK_ENABLE();
#if defined(PWR_CSR_SBF)
    const bool standby = PWR->CSR & PWR_CSR_SBF;
#elif defined(PWR_SR1_SBF)
    const bool standby = PWR->SR1 & PWR_SR1_SBF;
#else
    const bool standby = false;
#endif
    flags = (RCC->CSR & 0xFF000000u) | (standby ? 1u : 0u);
    RCC->CSR |= RCC_CSR_RMVF;
  }
  return flags;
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
