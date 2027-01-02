// The time base of the 48 MHz Cortex-M0 backends (numicro.cpp, samd21.cpp): millis(), micros(), the waits and vr::NoIrq on SysTick.
// One translation unit includes it, after its chip's header, clock64.h and rtos_lock.h. Apache-2.0.
#pragma once
#ifndef VR_EVERY_MS
#define VR_EVERY_MS()   // what the backend looks after in the interrupt
#endif
namespace verino {
namespace {
constexpr uint32_t kClock = 48000000u, kReload = kClock / 1000u - 1u;
volatile uint32_t g_ms = 0;

// SysTick time base, as on STM32 (stm32_common.cpp): while interrupts are off (vr::NoIrq) g_ms stops and SysTick keeps wrapping. A down-counter
// that jumped up by more than half its period since the last look has wrapped; the outermost NoIrq hands those wraps to g_ms.
struct {
  uint32_t ms = 0, val = kReload, wraps = 0;   // val: the full period, or the first look takes the start for a wrap
} g_st;

void systick_look() {   // interrupts off
  const uint32_t ms = g_ms, val = SysTick->VAL;
  if (ms != g_st.ms) {
    g_st.wraps = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) && val > kReload / 2 ? 1u : 0u;   // reloaded, not yet counted
  } else if (val > g_st.val + kReload / 2) {
    ++g_st.wraps;
  }
  g_st.ms = ms;
  g_st.val = val;
}
void systick_catch_up() {   // interrupts off
  systick_look();
  const uint32_t pending = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) ? 1u : 0u;
  if (g_st.wraps > pending) {
    const uint32_t k = g_st.wraps - pending;
    g_ms = g_ms + k;
    g_st.ms += k;
    g_st.wraps = pending;
  }
}
// n / 48 without a division: the Cortex-M0 has none. Exact for every n below 2^16.
constexpr uint32_t clocks_to_us(uint32_t n) { return (n * 43691u) >> 21; }
static_assert(kReload < 65536u && clocks_to_us(kReload) == 999u && clocks_to_us(47u) == 0u && clocks_to_us(48u) == 1u && clocks_to_us(47951u) == 998u);
}  // namespace

NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) {   // nested: only the outermost lock turns interrupts back on
    systick_catch_up();
    __enable_irq();
  }
}

uint32_t millis() { return g_ms; }
uint32_t micros() {
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  systick_look();
  const uint32_t us = (g_st.ms + g_st.wraps) * 1000u + clocks_to_us(kReload - g_st.val);
  __set_PRIMASK(primask);
  return us;
}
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
// At least `ms` (change note 0008): the first tick may come at once, so one more is waited.
void delay_ms(uint32_t ms) {
#if VR_RTOS
  if (detail::rtos_running()) {   // the other tasks run meanwhile
    const uint32_t t0 = millis(), want = ms < 0xFFFFFFFFu ? ms + 1u : ms;
    for (uint32_t done; (done = millis() - t0) < want;) vTaskDelay(TickType_t(want - done));
    return;
  }
#endif
  const uint32_t t0 = millis();
  const uint32_t want = ms < 0xFFFFFFFFu ? ms + 1u : ms;
  while (millis() - t0 < want) __WFI();
}
void delay_us(uint32_t us) {
  const uint32_t t0 = micros();
  while (micros() - t0 < us) {
  }
}

}  // namespace verino

extern "C" void SysTick_Handler() {
  verino::g_ms = verino::g_ms + 1;
  VR_EVERY_MS();
#if VR_RTOS_KERNEL
  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) xPortSysTickHandler();
#endif
}
