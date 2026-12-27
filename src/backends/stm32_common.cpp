// Parts shared by both STM32 backends (stand-alone and CubeMX mode). Apache-2.0.
#if defined(USE_HAL_DRIVER)
#include "verino.h"
#include "clock64.h"
#include "wall_clock.h"
#include "vr_hal.h"

#include <sys/time.h>

namespace verino {
namespace detail {
void tick_catch_up();
__attribute__((weak)) void tick_catch_up() {}   // timer time base (CubeMX): nothing to do
}  // namespace detail

NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) {  // nested: only the outermost lock turns interrupts back on
    detail::tick_catch_up();
    __enable_irq();
  }
}

// SysTick time base. With interrupts held off (vr::NoIrq: a DHT frame takes ~5 ms) the HAL tick stops while
// SysTick keeps wrapping. A down-counter that jumped up by more than half its period since the last look with the
// same tick has wrapped: micros() adds those wraps, and the outermost NoIrq hands them to the HAL tick when it
// ends (the pending SysTick interrupt counts one), so micros() never goes back and millis() loses nothing. Holds
// as long as micros() is called at least every 0.5 ms inside such a section. A changed LOAD (clock set-up) rewrites
// VAL, which is not a wrap.
namespace detail {
namespace {
struct SysTickClock {
  uint32_t tick, val, load, wraps;
} g_st;

void systick_look() {   // interrupts off
  const uint32_t tick = HAL_GetTick(), load = SysTick->LOAD + 1, val = SysTick->VAL;
  if (load != g_st.load) {
    g_st.load = load;
    g_st.wraps = 0;
  } else if (tick != g_st.tick) {
    g_st.wraps = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) && val > load / 2 ? 1u : 0u;   // reloaded, not yet counted
  } else if (val > g_st.val + load / 2) {
    ++g_st.wraps;
  }
  g_st.tick = tick;
  g_st.val = val;
}
}  // namespace

uint32_t systick_micros() {
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  systick_look();
  const uint32_t us = (g_st.tick + g_st.wraps) * 1000u + (g_st.load - g_st.val) / (g_st.load / 1000u);
  __set_PRIMASK(primask);
  return us;
}

void systick_catch_up() {   // interrupts off
  systick_look();
  const uint32_t pending = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) ? 1u : 0u;
  if (g_st.wraps > pending) {
    const uint32_t k = g_st.wraps - pending;
    uwTick += k;
    g_st.tick += k;
    g_st.wraps = pending;
  }
}
}  // namespace detail

namespace {
detail::Clock64 g_clock64;
}  // namespace
uint64_t millis64() {
  NoIrq lock;
  return g_clock64.ms(millis());
}
uint64_t micros64() {
  NoIrq lock;
  const uint32_t ms = millis();
  return g_clock64.us(ms, micros());
}

// Wall-clock time (set by vr::net::sync_time over SNTP): Unix milliseconds at a HAL tick. wall_clock.h
// carries it over the turn of the tick; vr::net queries again every hour.
namespace detail {
namespace {
WallClock g_wall;
}  // namespace
void set_wall_clock_ms(int64_t unix_ms) {
  NoIrq lock;
  g_wall.set(unix_ms, HAL_GetTick());
}
int64_t wall_clock_ms() {
  NoIrq lock;
  return g_wall.read(HAL_GetTick());
}

// Start flags for vr::reset_reason() and vr::sleep::reason(): RCC->CSR at the first call, then cleared (RMVF),
// plus bit 0 (always 0 in CSR) for "woke from STANDBY" (PWR SBF, left for vr::sleep to clear).
uint32_t stm32_boot_flags() {
  static uint32_t flags = 0;
  static bool read = false;
  if (!read) {
    read = true;
#if defined(PWR_CPUCR_SBF)   // STM32H7: PWR always has its clock, the reset flags are in RSR
    const bool standby = PWR->CPUCR & PWR_CPUCR_SBF;
    const uint32_t rsr = RCC->RSR;   // the same flags at other places: put where RCC_CSR has them on the other chips
    flags = (rsr & RCC_RSR_BORRSTF ? 1u << 25 : 0) | (rsr & RCC_RSR_PINRSTF ? 1u << 26 : 0) | (rsr & RCC_RSR_PORRSTF ? 1u << 27 : 0) |
            (rsr & RCC_RSR_SFTRSTF ? 1u << 28 : 0) | (rsr & RCC_RSR_IWDG1RSTF ? 1u << 29 : 0) | (rsr & RCC_RSR_WWDG1RSTF ? 1u << 30 : 0) |
            (rsr & RCC_RSR_LPWRRSTF ? 1u << 31 : 0) | (standby ? 1u : 0u);
    RCC->RSR |= RCC_RSR_RMVF;
#else
    __HAL_RCC_PWR_CLK_ENABLE();
#if defined(PWR_CSR_SBF)
    const bool standby = PWR->CSR & PWR_CSR_SBF;
#elif defined(PWR_CSR1_SBF)   // STM32F7
    const bool standby = PWR->CSR1 & PWR_CSR1_SBF;
#elif defined(PWR_SR1_SBF)
    const bool standby = PWR->SR1 & PWR_SR1_SBF;
#else
    const bool standby = false;
#endif
#if defined(RCC_CSR2_RMVF)   // STM32C0: the same bits in CSR2
    flags = (RCC->CSR2 & 0xFF000000u) | (standby ? 1u : 0u);
    RCC->CSR2 |= RCC_CSR2_RMVF;
#else
    flags = (RCC->CSR & 0xFF000000u) | (standby ? 1u : 0u);
    RCC->CSR |= RCC_CSR_RMVF;
#endif
#endif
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
