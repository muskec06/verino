// vr::sleep on STM32F4, F7, H7, F1, L4, G4, G0 and C0 (plan C-20b, C-40, C-40b, C-40c), included by verino_sleep.h only. Apache-2.0.
//
// light(): STOP mode (low-power regulator). Clocks stop, RAM, registers and pins are kept. Wake-up by the RTC
// wake-up timer (clocked by the LSI, ~32 kHz: RTC/16 = 0.5 ms steps up to 32 s, then 1 s steps) and/or by a
// pin edge through EXTI (RTC line 22 on F4, 20 on L4, 19 on G0, alarm line 17 on F1; the L4 RTC has the F4 register layout, the G0 RTC the v3 one with ICSR/SR/SCR; the F1 RTC is a 32-bit counter with an alarm only, run as a 1 kHz
// counter from the ~40 kHz LSI: the alarm is the wake-up timer). The CPU waits in WFI with interrupts masked, so no handler is needed: the pending
// EXTI line wakes it, and Verino clears the RTC's line before interrupts come back (a Pin callback on the wake
// pin still runs). After wake-up the clock tree (HSE, PLL, SYSCLK source) is restored as it was and the HAL
// tick is moved on by the time slept, measured with the RTC's calendar (4 ms steps). L4 and G0 enter STOP1 (HAL's
// low-power regulator choice) and wakes on MSI: the PLL is switched back on like on F4.
// G4: the L4's EXTI and PWR with the G0's RTC. C0: its RTC has no wake-up timer, so alarm A wakes it (1 ms steps, below 24 h).
// F7: the F4's EXTI and RTC; six WKUP pins with a polarity (PA0 is used), and the RTC wakes from STANDBY only with EIWUP set.
// F7 (and an F446 whose application turned it on): STOP switches the regulator's over-drive off; it comes back before the PLL is
// chosen again, because 216 MHz needs it.
// H7: the F4's RTC on EXTI line 19, all three domains go down together; the voltage scale is asked for again before the PLL is chosen.
// deep(): STANDBY. RAM is lost and the chip restarts; wake-up by the RTC timer or the WKUP pin (PA0: rising
// edge, wake_level true, on F4; on L4 and G0 WKUP1 = PA0 takes either level). VR_KEEP has no place on F4 parts without backup SRAM: keep values in vr::Settings.
// With Verino's own FreeRTOS copy (verino_rtos.h) light() stops every task and then moves the kernel's tick on as well: waits that ran out
// meanwhile end at once. In CubeMX mode with FreeRTOS: Err::Busy (Verino does not know that kernel's tick).
#pragma once
#include "vr_hal.h"
#if defined(VR_MODE_IOC)
#include "verino_ioc.h"
#endif
#if VR_RTOS_KERNEL
#include "../third_party/freertos/FreeRTOS.h"
#include "../third_party/freertos/task.h"
#endif

#if !defined(VR_STM32_SERIES_F4) && !defined(VR_STM32_SERIES_F7) && !defined(VR_STM32_SERIES_H7) && !defined(VR_STM32_SERIES_F1) && !defined(VR_STM32_SERIES_L4) && !defined(VR_STM32_SERIES_G0) && !defined(VR_STM32_SERIES_G4) && !defined(VR_STM32_SERIES_C0)
#error "vr::sleep on STM32 covers the F4, F7, H7, F1, L4, G4, G0 and C0 series so far"
#endif

#define VR_KEEP static_assert(false, "VR_KEEP: the STM32 keeps no RAM in STANDBY; store the value with vr::Settings");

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
#if defined(VR_STM32_SERIES_F4) || defined(VR_STM32_SERIES_F7)
constexpr unsigned kRtcLine = 22;
constexpr IRQn_Type kRtcIrq = RTC_WKUP_IRQn;
#if defined(VR_STM32_SERIES_F7)
inline void backup_write_enable() { PWR->CR1 |= PWR_CR1_DBP; }
inline void clear_standby_flags() { PWR->CR1 |= PWR_CR1_CSBF; PWR->CR2 |= PWR_CR2_CWUPF1; }
#else
inline void backup_write_enable() { PWR->CR |= PWR_CR_DBP; }
inline void clear_standby_flags() { PWR->CR |= PWR_CR_CSBF | PWR_CR_CWUF; }
#endif
inline volatile uint32_t& exti_imr() { return EXTI->IMR; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR; }
inline void exti_clear(uint32_t m) { EXTI->PR = m; }
inline void exti_rtc_arm() { exti_imr() |= 1u << kRtcLine; exti_rtsr() |= 1u << kRtcLine; }
#elif defined(VR_STM32_SERIES_F1)
constexpr unsigned kRtcLine = 17;
constexpr IRQn_Type kRtcIrq = RTC_Alarm_IRQn;
inline void backup_write_enable() { PWR->CR |= PWR_CR_DBP; }
inline volatile uint32_t& exti_imr() { return EXTI->IMR; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR; }
inline void exti_clear(uint32_t m) { EXTI->PR = m; }
inline void exti_rtc_arm() { exti_imr() |= 1u << kRtcLine; exti_rtsr() |= 1u << kRtcLine; }
inline void clear_standby_flags() { PWR->CR |= PWR_CR_CSBF | PWR_CR_CWUF; }
#elif defined(VR_STM32_SERIES_H7)
constexpr unsigned kRtcLine = 19;
constexpr IRQn_Type kRtcIrq = RTC_WKUP_IRQn;
inline void backup_write_enable() { PWR->CR1 |= PWR_CR1_DBP; }
inline volatile uint32_t& exti_imr() { return EXTI->IMR1; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR1; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR1; }
inline void exti_clear(uint32_t m) { EXTI->PR1 = m; }
inline void exti_rtc_arm() { exti_imr() |= 1u << kRtcLine; exti_rtsr() |= 1u << kRtcLine; }
inline void clear_standby_flags() { PWR->CPUCR |= PWR_CPUCR_CSSF; PWR->WKUPCR = PWR_WKUPCR_WKUPC1; }
#elif defined(VR_STM32_SERIES_L4) || defined(VR_STM32_SERIES_G4)
constexpr unsigned kRtcLine = 20;
constexpr IRQn_Type kRtcIrq = RTC_WKUP_IRQn;
inline void backup_write_enable() { PWR->CR1 |= PWR_CR1_DBP; }
inline volatile uint32_t& exti_imr() { return EXTI->IMR1; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR1; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR1; }
inline void exti_clear(uint32_t m) { EXTI->PR1 = m; }
inline void exti_rtc_arm() { exti_imr() |= 1u << kRtcLine; exti_rtsr() |= 1u << kRtcLine; }
inline void clear_standby_flags() { PWR->SCR = PWR_SCR_CSBF | PWR_SCR_CWUF; }
#else   // G0, C0: EXTI v2 (RPR1/FPR1, EXTICR in EXTI), the RTC wake-up is a direct line (19) that needs only its mask
constexpr unsigned kRtcLine = 19;
#if defined(VR_STM32_SERIES_C0)
constexpr IRQn_Type kRtcIrq = RTC_IRQn;
inline void backup_write_enable() {}   // no backup domain
#else
constexpr IRQn_Type kRtcIrq = RTC_TAMP_IRQn;
inline void backup_write_enable() { PWR->CR1 |= PWR_CR1_DBP; }
#endif
inline volatile uint32_t& exti_imr() { return EXTI->IMR1; }
inline volatile uint32_t& exti_rtsr() { return EXTI->RTSR1; }
inline volatile uint32_t& exti_ftsr() { return EXTI->FTSR1; }
inline void exti_clear(uint32_t m) { EXTI->RPR1 = m; EXTI->FPR1 = m; }
inline void exti_rtc_arm() { exti_imr() |= 1u << kRtcLine; }
inline void clear_standby_flags() { PWR->SCR = PWR_SCR_CSBF | PWR_SCR_CWUF; }
#endif

#if defined(VR_STM32_SERIES_F1)
// F1: the RTC is a 32-bit counter. LSI (~40 kHz) / 40 = 1 kHz, so the counter counts ms; the alarm (ALR) is the
// wake-up timer. Writes to PRL, CNT and ALR need CNF (configuration mode) and RTOFF between them.
inline bool rtc_wait_rtoff() {
  for (uint32_t t = HAL_GetTick(); !(RTC->CRL & RTC_CRL_RTOFF);)
    if (HAL_GetTick() - t > 20) return false;
  return true;
}
inline bool rtc_wutf() { return RTC->CRL & RTC_CRL_ALRF; }
inline void rtc_clear_wutf() { RTC->CRL &= ~RTC_CRL_ALRF; }
inline uint32_t rtc_cnt() {
  uint32_t h, l;
  do { h = RTC->CNTH; l = RTC->CNTL; } while (h != RTC->CNTH);
  return (h << 16) | l;
}
inline uint32_t rtc_ms() { return rtc_cnt(); }

inline bool rtc_ready() {
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_RCC_BKP_CLK_ENABLE();
  backup_write_enable();
  RCC->CSR |= RCC_CSR_LSION;
  for (uint32_t t = HAL_GetTick(); !(RCC->CSR & RCC_CSR_LSIRDY);)
    if (HAL_GetTick() - t > 10) return false;
  if (!(RCC->BDCR & RCC_BDCR_RTCEN)) {
    if (RCC->BDCR & RCC_BDCR_RTCSEL) {   // another clock was chosen: only a backup domain reset changes it
      RCC->BDCR |= RCC_BDCR_BDRST;
      RCC->BDCR &= ~RCC_BDCR_BDRST;
    }
    RCC->BDCR |= RCC_BDCR_RTCSEL_1 | RCC_BDCR_RTCEN;   // LSI
    for (uint32_t t = HAL_GetTick(); !(RTC->CRL & RTC_CRL_RSF);)
      if (HAL_GetTick() - t > 20) return false;
    if (!rtc_wait_rtoff()) return false;
    RTC->CRL |= RTC_CRL_CNF;
    RTC->PRLH = 0;
    RTC->PRLL = 39;   // 40 kHz / 40 = 1 kHz
    RTC->CRL &= ~RTC_CRL_CNF;
    if (!rtc_wait_rtoff()) return false;
  }
  return true;
}

inline bool wakeup_timer(uint32_t ms) {
  if (!rtc_wait_rtoff()) return false;
  RTC->CRH &= ~RTC_CRH_ALRIE;
  rtc_clear_wutf();
  if (ms) {
    uint32_t alarm = rtc_cnt() + ms;
    RTC->CRL |= RTC_CRL_CNF;
    RTC->ALRH = alarm >> 16;
    RTC->ALRL = alarm & 0xFFFF;
    RTC->CRL &= ~RTC_CRL_CNF;
    if (!rtc_wait_rtoff()) return false;
    RTC->CRH |= RTC_CRH_ALRIE;
  }
  exti_clear(1u << kRtcLine);
  if (ms) exti_rtc_arm();
  else exti_imr() &= ~(1u << kRtcLine);
  return true;
}
#else
// RTC flags: ISR on F4/L4; ICSR, SR (WUTF) and SCR (clear) on G0, G4 and C0 (alarm A in the place of the wake-up timer).
#if defined(VR_STM32_SERIES_G0) || defined(VR_STM32_SERIES_G4) || defined(VR_STM32_SERIES_C0)
inline bool rtc_inits() { return RTC->ICSR & RTC_ICSR_INITS; }
inline void rtc_init_enter() { RTC->ICSR |= RTC_ICSR_INIT; }
inline bool rtc_initf() { return RTC->ICSR & RTC_ICSR_INITF; }
inline void rtc_init_leave() { RTC->ICSR &= ~RTC_ICSR_INIT; }
#if defined(VR_STM32_SERIES_C0)
inline bool rtc_wutwf() { return RTC->ICSR & RTC_ICSR_ALRAWF; }
inline bool rtc_wutf() { return RTC->SR & RTC_SR_ALRAF; }
inline void rtc_clear_wutf() { RTC->SCR = RTC_SCR_CALRAF; }
#else
inline bool rtc_wutwf() { return RTC->ICSR & RTC_ICSR_WUTWF; }
inline bool rtc_wutf() { return RTC->SR & RTC_SR_WUTF; }
inline void rtc_clear_wutf() { RTC->SCR = RTC_SCR_CWUTF; }
#endif
#else
inline bool rtc_inits() { return RTC->ISR & RTC_ISR_INITS; }
inline void rtc_init_enter() { RTC->ISR |= RTC_ISR_INIT; }
inline bool rtc_initf() { return RTC->ISR & RTC_ISR_INITF; }
inline void rtc_init_leave() { RTC->ISR &= ~RTC_ISR_INIT; }
inline bool rtc_wutwf() { return RTC->ISR & RTC_ISR_WUTWF; }
inline bool rtc_wutf() { return RTC->ISR & RTC_ISR_WUTF; }
inline void rtc_clear_wutf() { RTC->ISR &= ~RTC_ISR_WUTF; }
#endif

inline void rtc_unlock() { RTC->WPR = 0xCA; RTC->WPR = 0x53; }
inline void rtc_lock() { RTC->WPR = 0xFF; }

// LSI on, RTC clocked by it, prescalers for 1 Hz (PREDIV_A 127, PREDIV_S 249: SSR counts 249..0 per second; C0: 31 and 999, the alarm needs ms).
#if defined(VR_STM32_SERIES_C0)
constexpr uint32_t kPrediv = 31, kSub = 999;
inline volatile uint32_t& lsi_reg() { return RCC->CSR2; }
inline volatile uint32_t& rtc_clock_reg() { return RCC->CSR1; }
constexpr uint32_t kLsiOn = RCC_CSR2_LSION, kLsiReady = RCC_CSR2_LSIRDY;
constexpr uint32_t kRtcSel = RCC_CSR1_RTCSEL, kRtcSelLsi = RCC_CSR1_RTCSEL_1, kRtcRst = RCC_CSR1_RTCRST, kRtcEn = RCC_CSR1_RTCEN;
#else
constexpr uint32_t kPrediv = 127, kSub = 249;
inline volatile uint32_t& lsi_reg() { return RCC->CSR; }
inline volatile uint32_t& rtc_clock_reg() { return RCC->BDCR; }
constexpr uint32_t kLsiOn = RCC_CSR_LSION, kLsiReady = RCC_CSR_LSIRDY;
constexpr uint32_t kRtcSel = RCC_BDCR_RTCSEL, kRtcSelLsi = RCC_BDCR_RTCSEL_1, kRtcRst = RCC_BDCR_BDRST, kRtcEn = RCC_BDCR_RTCEN;
#endif
inline bool rtc_ready() {
#if !defined(VR_STM32_SERIES_H7)   // its PWR always has a clock
  __HAL_RCC_PWR_CLK_ENABLE();
#endif
  backup_write_enable();
#if defined(VR_STM32_SERIES_G4) || defined(VR_STM32_SERIES_G0) || defined(VR_STM32_SERIES_C0)
  __HAL_RCC_RTCAPB_CLK_ENABLE();   // a gate of its own
#endif
  lsi_reg() |= kLsiOn;
  for (uint32_t t = HAL_GetTick(); !(lsi_reg() & kLsiReady);)
    if (HAL_GetTick() - t > 10) return false;
  if ((rtc_clock_reg() & kRtcSel) != kRtcSelLsi) {
    if (rtc_clock_reg() & kRtcSel) {   // another clock was chosen: only a backup domain reset changes it
      rtc_clock_reg() |= kRtcRst;
      rtc_clock_reg() &= ~kRtcRst;
    }
    rtc_clock_reg() |= kRtcSelLsi;   // LSI
  }
  rtc_clock_reg() |= kRtcEn;
  if (!rtc_inits() || RTC->PRER != ((kPrediv << 16) | kSub)) {
    rtc_unlock();
    rtc_init_enter();
    for (uint32_t t = HAL_GetTick(); !rtc_initf();)
      if (HAL_GetTick() - t > 10) { rtc_lock(); return false; }
    RTC->PRER = kSub;
    RTC->PRER |= kPrediv << 16;
    RTC->TR = 0;
    RTC->DR = 0x2101;   // 2000-01-01 (INITS: the calendar has been set)
    rtc_init_leave();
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
  return s * 1000 + (kSub - (ss & 0xFFFF)) * (1000 / (kSub + 1));
}

#if defined(VR_STM32_SERIES_C0)
// Alarm A at a time of day and sub-second; the date is not compared, so ms stays below 24 h.
inline bool wakeup_timer(uint32_t ms) {
  if (ms >= 86400000u) return false;
  rtc_unlock();
  RTC->CR &= ~(RTC_CR_ALRAE | RTC_CR_ALRAIE);
  for (uint32_t t = HAL_GetTick(); !rtc_wutwf();)
    if (HAL_GetTick() - t > 10) { rtc_lock(); return false; }
  rtc_clear_wutf();
  if (ms) {
    const uint32_t at = (rtc_ms() + (ms < 2 ? 2 : ms)) % 86400000u, s = at / 1000;   // 1 ms could pass before the alarm is on
    auto bcd = [](uint32_t v) { return (v / 10) << 4 | v % 10; };
    RTC->ALRMAR = RTC_ALRMAR_MSK4 | bcd(s / 3600) << 16 | bcd(s / 60 % 60) << 8 | bcd(s % 60);
    RTC->ALRMASSR = RTC_ALRMASSR_MASKSS | (kSub - at % 1000);   // all sub-second bits count
    RTC->CR |= RTC_CR_ALRAE | RTC_CR_ALRAIE;
  }
  rtc_lock();
  exti_clear(1u << kRtcLine);
  if (ms) exti_rtc_arm();
  else exti_imr() &= ~(1u << kRtcLine);
  return true;
}
#else
inline bool wakeup_timer(uint32_t ms) {
  rtc_unlock();
  RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
  for (uint32_t t = HAL_GetTick(); !rtc_wutwf();)
    if (HAL_GetTick() - t > 10) { rtc_lock(); return false; }
  rtc_clear_wutf();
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
  exti_clear(1u << kRtcLine);
  if (ms) exti_rtc_arm();
  else exti_imr() &= ~(1u << kRtcLine);
  return true;
}
#endif  // C0

#endif  // F1

// Pin-to-line routing: SYSCFG_EXTICR (4 bits per line) on F4/L4/G4, EXTI_EXTICR (8 bits per line) on G0 and C0.
#if defined(VR_STM32_SERIES_F1)
inline volatile uint32_t& exticr_reg(unsigned line) { return AFIO->EXTICR[line / 4]; }
constexpr unsigned kRouteBits = 4;
#elif defined(VR_STM32_SERIES_G0) || defined(VR_STM32_SERIES_C0)
inline volatile uint32_t& exticr_reg(unsigned line) { return EXTI->EXTICR[line / 4]; }
constexpr unsigned kRouteBits = 8;
#else
inline volatile uint32_t& exticr_reg(unsigned line) { return SYSCFG->EXTICR[line / 4]; }
constexpr unsigned kRouteBits = 4;
#endif
inline uint32_t exticr_get(unsigned line) {
#if defined(VR_STM32_SERIES_F1)
  __HAL_RCC_AFIO_CLK_ENABLE();
#elif !defined(VR_STM32_SERIES_G0) && !defined(VR_STM32_SERIES_C0)
  __HAL_RCC_SYSCFG_CLK_ENABLE();
#endif
  return exticr_reg(line);
}
inline void exticr_set(unsigned line, uint32_t v) { exticr_reg(line) = v; }
inline void exticr_route(unsigned line, uint32_t port) {
  unsigned sh = kRouteBits * (line % 4);
  uint32_t mask = ((1u << kRouteBits) - 1) << sh;
  exticr_reg(line) = (exticr_reg(line) & ~mask) | (port << sh);
}

#if defined(PWR_CR1_ODEN) && defined(PWR_CSR1_ODRDY)
#define VR_PWR_OD PWR->CR1, PWR->CSR1
#elif defined(PWR_CR_ODEN)
#define VR_PWR_OD PWR->CR, PWR->CSR
#endif
struct Clocks { uint32_t cr, cfgr; bool over_drive; };
#if defined(VR_PWR_OD)
constexpr uint32_t kOdOn = 1u << 16, kOdSwitch = 1u << 17;   // ODEN, ODSWEN in the control register; ODRDY, ODSWRDY in the status one
inline bool over_drive_on(volatile uint32_t& cr, volatile uint32_t&) { return cr & kOdOn; }
inline void over_drive_back(volatile uint32_t& cr, volatile uint32_t& csr) {
  cr |= kOdOn;
  while (!(csr & kOdOn)) {}
  cr |= kOdSwitch;
  while (!(csr & kOdSwitch)) {}
}
inline Clocks save_clocks() { return {RCC->CR, RCC->CFGR, over_drive_on(VR_PWR_OD)}; }
#else
inline Clocks save_clocks() { return {RCC->CR, RCC->CFGR, false}; }
#endif
inline void restore_clocks(const Clocks& c) {   // after STOP the chip runs on HSI
  if (c.cr & RCC_CR_HSEON) { RCC->CR |= RCC_CR_HSEON; while (!(RCC->CR & RCC_CR_HSERDY)) {} }
#if defined(VR_STM32_SERIES_H7)
  if (c.cr & RCC_CR_PLL1ON) { RCC->CR |= RCC_CR_PLL1ON; while (!(RCC->CR & RCC_CR_PLL1RDY)) {} }
  PWR->D3CR = PWR->D3CR;   // the same scale again: ready before 400 MHz comes back
  while (!(PWR->D3CR & PWR_D3CR_VOSRDY)) {}
#elif defined(RCC_CR_PLLON)   // the C0 has no PLL
  if (c.cr & RCC_CR_PLLON) { RCC->CR |= RCC_CR_PLLON; while (!(RCC->CR & RCC_CR_PLLRDY)) {} }
#endif
#if defined(VR_PWR_OD)
  if (c.over_drive) over_drive_back(VR_PWR_OD);
#endif
#undef VR_PWR_OD
#if defined(VR_STM32_SERIES_G4)   // RM0440: above 80 MHz the AHB runs at half speed for 1 us first
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_HPRE) | RCC_CFGR_HPRE_DIV2;
#endif
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | (c.cfgr & RCC_CFGR_SW);
  while ((RCC->CFGR & RCC_CFGR_SWS) != ((c.cfgr & RCC_CFGR_SW) << RCC_CFGR_SWS_Pos)) {}
#if defined(VR_STM32_SERIES_G4)
  for (volatile uint32_t spin = 100; spin; spin = spin - 1) {}   // over 1 us at 85 MHz
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_HPRE) | (c.cfgr & RCC_CFGR_HPRE);
#endif
}

inline IRQn_Type exti_irq(unsigned line) {
#if defined(VR_STM32_SERIES_G0) || defined(VR_STM32_SERIES_C0)
  return line < 2 ? EXTI0_1_IRQn : line < 4 ? EXTI2_3_IRQn : EXTI4_15_IRQn;
#else
  return line < 5 ? IRQn_Type(EXTI0_IRQn + line) : line < 10 ? EXTI9_5_IRQn : EXTI15_10_IRQn;
#endif
}

}  // namespace detail_stm32

inline Wake reason() {
  using namespace detail_stm32;
  if (!g_reason_read) {   // first call: did this start come out of STANDBY?
    g_reason_read = true;
    if (verino::detail::stm32_boot_flags() & 1u) {   // read before SBF is cleared here (vr::reset_reason)
      g_reason = rtc_wutf() ? Wake::Timer : Wake::Pin;
      clear_standby_flags();
    }
  }
  return g_reason;
}

inline Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false) {
  using namespace detail_stm32;
  reason();
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
#if defined(VR_IOC_FREERTOS) && VR_IOC_FREERTOS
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
    cr = exticr_get(line);
    exticr_route(line, wake_pin / 16);
    if (wake_level) exti_rtsr() |= 1u << line; else exti_ftsr() |= 1u << line;
    exti_imr() |= 1u << line;
  }
  bool rtc_on = NVIC_GetEnableIRQ(kRtcIrq), pin_on = wake_pin != kNoPin && NVIC_GetEnableIRQ(exti_irq(line));
  __disable_irq();
  if (ms) NVIC_EnableIRQ(kRtcIrq);
  if (wake_pin != kNoPin) NVIC_EnableIRQ(exti_irq(line));
  Clocks clk = save_clocks();
  uint32_t t0 = rtc_ms();
  HAL_SuspendTick();
#if defined(VR_STM32_SERIES_C0)
  HAL_PWR_EnterSTOPMode(PWR_MAINREGULATOR_ON, PWR_STOPENTRY_WFI);   // the only one it has
#else
  HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
#endif
  restore_clocks(clk);
  HAL_ResumeTick();
  uint32_t slept = rtc_ms() - t0;
  if (slept > 86400000u) slept += 86400000u;   // across midnight
  uwTick += slept;
  bool by_timer = rtc_wutf();
  g_reason = by_timer ? Wake::Timer : Wake::Pin;
  wakeup_timer(0);                              // timer off, its line cleared
  NVIC_ClearPendingIRQ(kRtcIrq);
  if (!rtc_on) NVIC_DisableIRQ(kRtcIrq);
  if (wake_pin != kNoPin) {
    exti_imr() = (exti_imr() & ~(1u << line)) | (imr & (1u << line));
    exti_rtsr() = (exti_rtsr() & ~(1u << line)) | (rtsr & (1u << line));
    exti_ftsr() = (exti_ftsr() & ~(1u << line)) | (ftsr & (1u << line));
    exticr_set(line, cr);
    if (!pin_on) {   // nobody else listens on this line: drop the edge that woke us
      exti_clear(1u << line);
      NVIC_ClearPendingIRQ(exti_irq(line));
      NVIC_DisableIRQ(exti_irq(line));
    }
  }
  __enable_irq();
#if VR_RTOS_KERNEL
  if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) xTaskCatchUpTicks(slept);
#endif
  return Err::Ok;
}

// Does not return on success. Err::Invalid: no wake source, or a pin other than PA0 (F4: and a falling level).
inline Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false) {
  using namespace detail_stm32;
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
#if defined(VR_STM32_SERIES_F4) || defined(VR_STM32_SERIES_F1)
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
  if (!rtc_ready() || !wakeup_timer(ms)) return Err::Busy;   // PWR has its clock now
#if defined(VR_STM32_SERIES_F4) || defined(VR_STM32_SERIES_F1)
#if defined(PWR_CSR_EWUP1)   // F446: two wake-up pins, PA0 is the first
  const uint32_t ewup = PWR_CSR_EWUP1;
#else
  const uint32_t ewup = PWR_CSR_EWUP;
#endif
  if (wake_pin != kNoPin) PWR->CSR |= ewup; else PWR->CSR &= ~ewup;
  PWR->CR |= PWR_CR_CWUF;
#elif defined(VR_STM32_SERIES_F7)
  HAL_PWR_DisableWakeUpPin(PWR_WAKEUP_PIN1);
  PWR->CR2 |= PWR_CR2_CWUPF1;
  if (ms) PWR->CSR1 |= PWR_CSR1_EIWUP; else PWR->CSR1 &= ~PWR_CSR1_EIWUP;   // the RTC's way out of STANDBY
  if (wake_pin != kNoPin) HAL_PWR_EnableWakeUpPin(wake_level ? PWR_WAKEUP_PIN1_HIGH : PWR_WAKEUP_PIN1_LOW);
#elif defined(VR_STM32_SERIES_H7)
  HAL_PWR_DisableWakeUpPin(PWR_WAKEUP_PIN1);
  PWR->WKUPCR = PWR_WKUPCR_WKUPC1;
  if (wake_pin != kNoPin) HAL_PWR_EnableWakeUpPin(wake_level ? PWR_WAKEUP_PIN1_HIGH : PWR_WAKEUP_PIN1_LOW);
#else
  HAL_PWR_DisableWakeUpPin(PWR_WAKEUP_PIN1);
  PWR->SCR = PWR_SCR_CWUF;   // all wake-up flags
  if (wake_pin != kNoPin) HAL_PWR_EnableWakeUpPin(wake_level ? PWR_WAKEUP_PIN1_HIGH : PWR_WAKEUP_PIN1_LOW);
#endif
  HAL_PWR_EnterSTANDBYMode();
  return Err::Busy;
}

}  // namespace verino::sleep
