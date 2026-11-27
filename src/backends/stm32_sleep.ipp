// vr::sleep on STM32F4 and L4 (plan C-20b, C-40), included by verino_sleep.h only. Apache-2.0.
//
// light(): STOP mode (low-power regulator). Clocks stop, RAM, registers and pins are kept. Wake-up by the RTC
// wake-up timer (clocked by the LSI, ~32 kHz: RTC/16 = 0.5 ms steps up to 32 s, then 1 s steps) and/or by a
// pin edge through EXTI (RTC line 22 on F4, 20 on L4; the L4 RTC has the F4 register layout). The CPU waits in WFI with interrupts masked, so no handler is needed: the pending
// EXTI line wakes it, and Verino clears the RTC's line before interrupts come back (a Pin callback on the wake
// pin still runs). After wake-up the clock tree (HSE, PLL, SYSCLK source) is restored as it was and the HAL
// tick is moved on by the time slept, measured with the RTC's calendar (4 ms steps). L4 enters STOP1 (HAL's
// low-power regulator choice) and wakes on MSI: the PLL is switched back on like on F4.
// deep(): STANDBY. RAM is lost and the chip restarts; wake-up by the RTC timer or the WKUP pin (PA0: rising
// edge, wake_level true, on F4; on L4 WKUP1 = PA0 takes either level). VR_KEEP has no place on F4 parts without backup SRAM: keep values in vr::Settings.
// Not with an RTOS (its tick is SysTick, stopped in STOP): Err::Busy.
#pragma once
#include "vr_hal.h"

#if !defined(VR_STM32_SERIES_F4) && !defined(VR_STM32_SERIES_L4)
#error "vr::sleep on STM32 covers the F4 and L4 series so far (C-20b, C-40)"
#endif

#define VR_KEEP static_assert(false, "VR_KEEP: STM32 F4 and L4 keep no RAM in STANDBY; store the value with vr::Settings");

namespace verino::detail { uint32_t stm32_boot_flags(); }   // stm32_common.cpp

namespace verino::sleep {
namespace detail_stm32 {

inline Wake g_reason = Wake::PowerOn;
inline bool g_reason_read = false;

inline GPIO_TypeDef* port_of(PinId p) {
  return reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + (p / 16) * (GPIOB_BASE - GPIOA_BASE));
}
inline bool level_of(PinId p) { return (port_of(p)->IDR >> (p % 16)) & 1; }

// Family differences in one place: the backup-domain write enable, the EXTI registers, the RTC wake-up line.
#if defined(VR_STM32_SERIES_F4)
constexpr unsigned kRtcLine = 22;
inline void backup_write_enable() { PWR->CR |= PWR_CR_DBP; }
inline volatile uint32_t& exti_imr() { return EXTI->IMR; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR; }
inline volatile uint32_t& exti_pr() { return EXTI->PR; }
inline void clear_standby_flags() { PWR->CR |= PWR_CR_CSBF | PWR_CR_CWUF; }
#else   // L4
constexpr unsigned kRtcLine = 20;
inline void backup_write_enable() { PWR->CR1 |= PWR_CR1_DBP; }
inline volatile uint32_t& exti_imr() { return EXTI->IMR1; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR1; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR1; }
inline volatile uint32_t& exti_pr() { return EXTI->PR1; }
inline void clear_standby_flags() { PWR->SCR = PWR_SCR_CSBF | PWR_SCR_CWUF; }
#endif

inline void rtc_unlock() { RTC->WPR = 0xCA; RTC->WPR = 0x53; }
inline void rtc_lock() { RTC->WPR = 0xFF; }

// LSI on, RTC clocked by it, prescalers for 1 Hz (PREDIV_A 127, PREDIV_S 249: SSR counts 249..0 per second).
inline bool rtc_ready() {
  __HAL_RCC_PWR_CLK_ENABLE();
  backup_write_enable();
  RCC->CSR |= RCC_CSR_LSION;
  for (uint32_t t = HAL_GetTick(); !(RCC->CSR & RCC_CSR_LSIRDY);)
    if (HAL_GetTick() - t > 10) return false;
  if ((RCC->BDCR & RCC_BDCR_RTCSEL) != RCC_BDCR_RTCSEL_1) {
    if (RCC->BDCR & RCC_BDCR_RTCSEL) {   // another clock was chosen: only a backup domain reset changes it
      RCC->BDCR |= RCC_BDCR_BDRST;
      RCC->BDCR &= ~RCC_BDCR_BDRST;
    }
    RCC->BDCR |= RCC_BDCR_RTCSEL_1;   // LSI
  }
  RCC->BDCR |= RCC_BDCR_RTCEN;
  if (!(RTC->ISR & RTC_ISR_INITS) || RTC->PRER != ((127u << 16) | 249u)) {
    rtc_unlock();
    RTC->ISR |= RTC_ISR_INIT;
    for (uint32_t t = HAL_GetTick(); !(RTC->ISR & RTC_ISR_INITF);)
      if (HAL_GetTick() - t > 10) { rtc_lock(); return false; }
    RTC->PRER = 249u;
    RTC->PRER |= 127u << 16;
    RTC->TR = 0;
    RTC->DR = 0x2101;   // 2000-01-01 (INITS: the calendar has been set)
    RTC->ISR &= ~RTC_ISR_INIT;
    rtc_lock();
  }
  return true;
}

// Calendar time of day in ms (wraps at midnight; sleeps are far shorter).
inline uint32_t rtc_ms() {
  uint32_t ss, tr;
  do {
    ss = RTC->SSR;
    tr = RTC->TR;
    (void)RTC->DR;   // unlock the shadow registers
  } while (ss != RTC->SSR);
  auto bcd = [](uint32_t v) { return (v >> 4) * 10 + (v & 15); };
  uint32_t s = bcd((tr >> 16) & 0x3F) * 3600 + bcd((tr >> 8) & 0x7F) * 60 + bcd(tr & 0x7F);
  return s * 1000 + (249 - (ss & 0xFFFF)) * 4;
}

inline bool wakeup_timer(uint32_t ms) {
  rtc_unlock();
  RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
  for (uint32_t t = HAL_GetTick(); !(RTC->ISR & RTC_ISR_WUTWF);)
    if (HAL_GetTick() - t > 10) { rtc_lock(); return false; }
  RTC->ISR &= ~RTC_ISR_WUTF;
  if (ms) {
    RTC->CR &= ~RTC_CR_WUCKSEL;
    if (ms <= 32000) {
      RTC->WUTR = ms * 2 - 1;        // RTC/16 from ~32 kHz: 2 steps per ms
    } else {
      RTC->WUTR = (ms + 999) / 1000 - 1;
      RTC->CR |= RTC_CR_WUCKSEL_2;   // ck_spre, 1 Hz
    }
    RTC->CR |= RTC_CR_WUTE | RTC_CR_WUTIE;
  }
  rtc_lock();
  exti_pr() = 1u << kRtcLine;
  if (ms) { exti_imr() |= 1u << kRtcLine; exti_rtsr() |= 1u << kRtcLine; }
  else exti_imr() &= ~(1u << kRtcLine);
  return true;
}

struct Clocks { uint32_t cr, cfgr; };
inline Clocks save_clocks() { return {RCC->CR, RCC->CFGR}; }
inline void restore_clocks(const Clocks& c) {   // after STOP the chip runs on HSI
  if (c.cr & RCC_CR_HSEON) { RCC->CR |= RCC_CR_HSEON; while (!(RCC->CR & RCC_CR_HSERDY)) {} }
  if (c.cr & RCC_CR_PLLON) { RCC->CR |= RCC_CR_PLLON; while (!(RCC->CR & RCC_CR_PLLRDY)) {} }
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | (c.cfgr & RCC_CFGR_SW);
  while ((RCC->CFGR & RCC_CFGR_SWS) != ((c.cfgr & RCC_CFGR_SW) << RCC_CFGR_SWS_Pos)) {}
}

inline IRQn_Type exti_irq(unsigned line) {
  return line < 5 ? IRQn_Type(EXTI0_IRQn + line) : line < 10 ? EXTI9_5_IRQn : EXTI15_10_IRQn;
}

}  // namespace detail_stm32

inline Wake reason() {
  using namespace detail_stm32;
  if (!g_reason_read) {   // first call: did this start come out of STANDBY?
    g_reason_read = true;
    if (verino::detail::stm32_boot_flags() & 1u) {   // read before SBF is cleared here (vr::reset_reason)
      g_reason = (RTC->ISR & RTC_ISR_WUTF) ? Wake::Timer : Wake::Pin;
      clear_standby_flags();
    }
  }
  return g_reason;
}

inline Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false) {
  using namespace detail_stm32;
  reason();
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
#if defined(VR_RTOS) && VR_RTOS
  return Err::Busy;
#endif
  if (wake_pin != kNoPin && level_of(wake_pin) == wake_level) {   // already there: no edge would come
    g_reason = Wake::Pin;
    return Err::Ok;
  }
  if (!rtc_ready() || !wakeup_timer(ms)) {
    log::error("sleep: the RTC (LSI) did not start");
    return Err::Busy;
  }
  unsigned line = wake_pin % 16;
  uint32_t imr = exti_imr(), rtsr = exti_rtsr(), ftsr = exti_ftsr(), cr = 0;
  if (wake_pin != kNoPin) {
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    cr = SYSCFG->EXTICR[line / 4];
    SYSCFG->EXTICR[line / 4] = (cr & ~(0xFu << (4 * (line % 4)))) | (uint32_t(wake_pin / 16) << (4 * (line % 4)));
    if (wake_level) exti_rtsr() |= 1u << line; else exti_ftsr() |= 1u << line;
    exti_imr() |= 1u << line;
  }
  bool rtc_on = NVIC_GetEnableIRQ(RTC_WKUP_IRQn), pin_on = wake_pin != kNoPin && NVIC_GetEnableIRQ(exti_irq(line));
  __disable_irq();
  if (ms) NVIC_EnableIRQ(RTC_WKUP_IRQn);
  if (wake_pin != kNoPin) NVIC_EnableIRQ(exti_irq(line));
  Clocks clk = save_clocks();
  uint32_t t0 = rtc_ms();
  HAL_SuspendTick();
  HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
  restore_clocks(clk);
  HAL_ResumeTick();
  uint32_t slept = rtc_ms() - t0;
  if (slept > 86400000u) slept += 86400000u;   // across midnight
  uwTick += slept;
  bool by_timer = RTC->ISR & RTC_ISR_WUTF;
  g_reason = by_timer ? Wake::Timer : Wake::Pin;
  wakeup_timer(0);                              // timer off, its line cleared
  NVIC_ClearPendingIRQ(RTC_WKUP_IRQn);
  if (!rtc_on) NVIC_DisableIRQ(RTC_WKUP_IRQn);
  if (wake_pin != kNoPin) {
    exti_imr() = (exti_imr() & ~(1u << line)) | (imr & (1u << line));
    exti_rtsr() = (exti_rtsr() & ~(1u << line)) | (rtsr & (1u << line));
    exti_ftsr() = (exti_ftsr() & ~(1u << line)) | (ftsr & (1u << line));
    SYSCFG->EXTICR[line / 4] = cr;
    if (!pin_on) {   // nobody else listens on this line: drop the edge that woke us
      exti_pr() = 1u << line;
      NVIC_ClearPendingIRQ(exti_irq(line));
      NVIC_DisableIRQ(exti_irq(line));
    }
  }
  __enable_irq();
  return Err::Ok;
}

// Does not return on success. Err::Invalid: no wake source, or a pin other than PA0 (F4: and a falling level).
inline Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false) {
  using namespace detail_stm32;
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
#if defined(VR_STM32_SERIES_F4)
  if (wake_pin != kNoPin && (wake_pin != 0 || !wake_level)) {
    log::error("sleep: STANDBY wakes only on PA0 (WKUP) rising: use light() for other pins");
    return Err::Invalid;
  }
#else
  if (wake_pin != kNoPin && wake_pin != 0) {
    log::error("sleep: STANDBY wakes only on PA0 (WKUP1) here: use light() for other pins");
    return Err::Invalid;
  }
#endif
  if (!rtc_ready() || !wakeup_timer(ms)) return Err::Busy;
  __HAL_RCC_PWR_CLK_ENABLE();
#if defined(VR_STM32_SERIES_F4)
  if (wake_pin != kNoPin) PWR->CSR |= PWR_CSR_EWUP; else PWR->CSR &= ~PWR_CSR_EWUP;
  PWR->CR |= PWR_CR_CWUF;
#else
  HAL_PWR_DisableWakeUpPin(PWR_WAKEUP_PIN1);
  PWR->SCR = PWR_SCR_CWUF;   // all wake-up flags
  if (wake_pin != kNoPin) HAL_PWR_EnableWakeUpPin(wake_level ? PWR_WAKEUP_PIN1_HIGH : PWR_WAKEUP_PIN1_LOW);
#endif
  HAL_PWR_EnterSTANDBYMode();
  return Err::Busy;
}

}  // namespace verino::sleep
