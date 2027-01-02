// Verino watchdog and reset reason (opt-in: #include <verino_watchdog.h>). Apache-2.0.
//
//   if (vr::reset_reason() == vr::Reset::Watchdog) vr::log::warn("the last run hung");
//   vr::watchdog::begin(2000);     // restart the chip when feed() has not been called for 2 s
//   for (;;) { work(); vr::watchdog::feed(); }
//   vr::restart();                 // software restart (reset_reason() is then Reset::Software)
//
// begin() cannot be undone: once running, the watchdog runs until the chip restarts (STM32's IWDG cannot be
// stopped at all; on ESP32 Verino keeps the same rule). begin() again sets another timeout.
// ESP32: ESP-IDF's task watchdog (TIMG0) watches the task that called begin(); feed() must come from that task.
//   Several tasks: each calls begin() with the same timeout and then feed(); the chip restarts when any one of them stops (the timeout is
//   one for all: the last begin() sets it).
//   On a timeout the panic handler prints the hung task's backtrace and restarts the chip. The idle tasks are
//   not watched by Verino's begin() (only the app). Timeout 1 ms .. ~1 h.
// STM32: the independent watchdog (IWDG), clocked by the LSI. The LSI is not precise (F4: 17..47 kHz, nominal
//   32 kHz; F1: 30..60 kHz, nominal 40 kHz), so the real timeout is between about half and one and a half
//   times the one asked for: leave room.
//   1 ms .. 32 s. It keeps running in STOP and STANDBY: a vr::sleep longer than the timeout restarts the chip.
// Native: begin() and feed() are recorded; native::watchdog_expired() tells a test that the app missed a feed.
// Header-only on hardware, like verino_sleep.h: only programs that include it link this code.
#pragma once
#include "verino.h"

namespace verino {
// Why the chip started. Sleep: woke from deep sleep (ESP32) or STANDBY (STM32), see vr::sleep::reason().
// Panic: a crash (ESP32: exception, abort, interrupt watchdog); Watchdog is the one started by vr::watchdog.
enum class Reset : uint8_t { PowerOn, Pin, Software, Watchdog, Panic, Brownout, Sleep, Other };
}  // namespace verino

#if defined(ESP_PLATFORM)
#include "esp_system.h"
#include "esp_task_wdt.h"

namespace verino {
inline Reset reset_reason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return Reset::PowerOn;
    case ESP_RST_EXT: return Reset::Pin;
    case ESP_RST_SW: return Reset::Software;
    case ESP_RST_TASK_WDT: return Reset::Watchdog;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_WDT: return Reset::Panic;
    case ESP_RST_BROWNOUT: return Reset::Brownout;
    case ESP_RST_DEEPSLEEP: return Reset::Sleep;
    default: return Reset::Other;
  }
}
[[noreturn]] inline void restart() {
  esp_restart();
}

namespace watchdog {
inline Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0) return Err::Invalid;
  const esp_task_wdt_config_t cfg = {timeout_ms, 0 /* no idle tasks */, true /* panic: restart */};
  esp_err_t e = esp_task_wdt_reconfigure(&cfg);
  if (e == ESP_ERR_INVALID_STATE) e = esp_task_wdt_init(&cfg);   // CONFIG_ESP_TASK_WDT_INIT off
  if (e != ESP_OK) return Err::Invalid;
  if (esp_task_wdt_status(nullptr) != ESP_OK && esp_task_wdt_add(nullptr) != ESP_OK) return Err::Busy;
  esp_task_wdt_reset();
  return Err::Ok;
}
inline void feed() { esp_task_wdt_reset(); }
}  // namespace watchdog
}  // namespace verino

#elif defined(VR_BACKEND_MCUX)
#include "fsl_device_registers.h"

namespace verino {
// SRC->SRSR keeps its bits across resets until they are written back as 1, so the first call reads them and
// clears them: the next restart then shows only its own cause. A call after the first returns the same answer.
inline Reset reset_reason() {
  static bool read = false;
  static Reset why = Reset::Other;
  if (!read) {
    read = true;
    const uint32_t f = SRC->SRSR;
    SRC->SRSR = f;
    if (f & (SRC_SRSR_WDOG_RST_B_MASK | SRC_SRSR_WDOG3_RST_B_MASK)) why = Reset::Watchdog;
    else if (f & SRC_SRSR_LOCKUP_SYSRESETREQ_MASK) why = Reset::Software;
    else if (f & SRC_SRSR_IPP_RESET_B_MASK) why = Reset::PowerOn;
    else if (f & SRC_SRSR_IPP_USER_RESET_B_MASK) why = Reset::Pin;
  }
  return why;
}
[[noreturn]] inline void restart() {
  NVIC_SystemReset();
}

namespace watchdog {
// WDOG1, 0.5 s per count: 500 ms .. 128 s. The timeout is rounded up. WDE cannot be cleared once set.
inline Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0 || timeout_ms > 128000u) return Err::Invalid;
  const uint32_t counts = (timeout_ms + 499u) / 500u;
  WDOG1->WCR = static_cast<uint16_t>(WDOG_WCR_WT(counts - 1u) | WDOG_WCR_WDA_MASK | WDOG_WCR_SRS_MASK | WDOG_WCR_WDE_MASK);
  WDOG1->WSR = 0x5555;
  WDOG1->WSR = 0xAAAA;
  return Err::Ok;
}
inline void feed() {
  WDOG1->WSR = 0x5555;
  WDOG1->WSR = 0xAAAA;
}
}  // namespace watchdog
}  // namespace verino

#elif defined(VR_BACKEND_SAMD21)
// SAM D21 (backends/samd21.cpp): the WDT on the 32 kHz RC oscillator, 1 ms .. 13 s. It has twelve intervals, each twice the one before: the one taken is never
// shorter than the time asked for (16 % is left for the oscillator) and mostly less than twice as long; 1000 ms gives 2 s. It runs in sleep: a vr::sleep longer
// than the interval restarts the chip. Err::Busy when the chip's fuses keep it on.
namespace verino {
Reset reset_reason();
[[noreturn]] void restart();
namespace watchdog {
Err begin(uint32_t timeout_ms);
void feed();
}  // namespace watchdog
}  // namespace verino

#elif defined(VR_BACKEND_NUMICRO)
// NuMicro M031/M032 (backends/numicro.cpp): the WDT on the 38.4 kHz RC oscillator, 1 ms .. 23 s. It has nine intervals, each four times the one
// before: the one taken is never shorter than the time asked for (15 % is left for the oscillator) and at most about five times as long; 1000 ms
// gives 1.7 s, 2000 ms gives 6.9 s. It runs in sleep: a vr::sleep longer than the interval restarts the chip.
namespace verino {
Reset reset_reason();
[[noreturn]] void restart();
namespace watchdog {
Err begin(uint32_t timeout_ms);
void feed();
}  // namespace watchdog
}  // namespace verino

#elif defined(VR_BACKEND_NRF52)
// nRF52 (backends/nrf52.cpp): WDT on the 32768 Hz clock, 1 ms .. 36 h. It runs in light sleep and stops in System OFF.
// Its timeout cannot be changed once it runs, not even by a software restart: begin() then returns Err::Busy.
namespace verino {
Reset reset_reason();
[[noreturn]] void restart();
namespace watchdog {
Err begin(uint32_t timeout_ms);
void feed();
}  // namespace watchdog
}  // namespace verino

#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#include "vr_hal.h"

namespace verino {
namespace detail {
// RCC->CSR as it was at start (cleared with RMVF afterwards) plus bit 0 = woke from STANDBY. stm32_common.cpp;
// vr::sleep::reason() reads it too, so both see the same start whichever is asked first.
uint32_t stm32_boot_flags();
}  // namespace detail


#if defined(RCC_CSR2_RMVF)   // STM32C0: the flags sit in CSR2, at the G0 bit positions
#define VR_RCC_FLAG(x) RCC_CSR2_##x
#elif defined(RCC_RSR_RMVF)   // STM32H7: stm32_boot_flags() puts RSR's flags where the F4 has them
#define VR_RCC_FLAG(x) detail::h7_flag::x
namespace detail::h7_flag {
constexpr uint32_t BORRSTF = 1u << 25, PINRSTF = 1u << 26, PORRSTF = 1u << 27, SFTRSTF = 1u << 28, IWDGRSTF = 1u << 29, WWDGRSTF = 1u << 30,
                   LPWRRSTF = 1u << 31;
}
#else
#define VR_RCC_FLAG(x) RCC_CSR_##x
#endif
#if !defined(IWDG) && defined(IWDG1)
#define IWDG IWDG1   // STM32H7
#endif

inline Reset reset_reason() {
  const uint32_t f = detail::stm32_boot_flags();
  if (f & (VR_RCC_FLAG(IWDGRSTF) | VR_RCC_FLAG(WWDGRSTF))) return Reset::Watchdog;
  if (f & VR_RCC_FLAG(SFTRSTF)) return Reset::Software;
  if (f & 1u) return Reset::Sleep;
  if (f & VR_RCC_FLAG(LPWRRSTF)) return Reset::Other;
#if defined(RCC_CSR_PORRSTF) || defined(RCC_RSR_RMVF)
  if (f & VR_RCC_FLAG(PORRSTF)) return Reset::PowerOn;   // POR also sets BORRSTF and PINRSTF
#endif
#if defined(RCC_CSR_PWRRSTF) || defined(RCC_CSR2_PWRRSTF)
  if (f & VR_RCC_FLAG(PWRRSTF)) return Reset::PowerOn;   // G0, C0: BOR or POR
#endif
#if defined(RCC_RSR_RMVF) || (defined(RCC_CSR_BORRSTF) && (defined(RCC_CSR_PORRSTF) || defined(RCC_CSR_PWRRSTF)))
  if (f & VR_RCC_FLAG(BORRSTF)) return Reset::Brownout;
#elif defined(RCC_CSR_BORRSTF)
  if (f & RCC_CSR_BORRSTF) return Reset::PowerOn;   // L4: no POR flag, BORRSTF marks a power-on or a brownout
#endif
  if (f & VR_RCC_FLAG(PINRSTF)) return Reset::Pin;
  return Reset::Other;
}
[[noreturn]] inline void restart() {
  NVIC_SystemReset();
}

namespace watchdog {
// LSI nominal 32 kHz (F1: 40 kHz); prescaler 4 << PR (PR 0..6), reload 12 bits.
#if defined(STM32F1)
constexpr uint32_t kLsiHz = 40000;
#else
constexpr uint32_t kLsiHz = 32000;
#endif
inline Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0) return Err::Invalid;
  uint32_t pr = 0;
  uint32_t ticks = 0;
  for (; pr <= 6; ++pr) {
    ticks = (uint64_t(timeout_ms) * kLsiHz / 1000u) >> (pr + 2);
    if (ticks <= 0x1000) break;
  }
  if (pr > 6) return Err::Invalid;   // > 32.768 s (F1: 26.2 s)
  if (ticks == 0) ticks = 1;
  IWDG->KR = 0xCCCC;   // start (also starts the LSI)
  IWDG->KR = 0x5555;   // unlock PR and RLR
  IWDG->PR = pr;
  IWDG->RLR = ticks - 1;
  for (uint32_t t = HAL_GetTick(); IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU);)   // registers take ~5 LSI clocks
    if (HAL_GetTick() - t > 50) return Err::Timeout;
  IWDG->KR = 0xAAAA;   // reload: counting starts again from RLR
  return Err::Ok;
}
inline void feed() { IWDG->KR = 0xAAAA; }
}  // namespace watchdog
}  // namespace verino

#else   // native
namespace verino {
Reset reset_reason();
void restart();   // native: recorded (native::restart_count), returns
namespace watchdog {
Err begin(uint32_t timeout_ms);
void feed();
}  // namespace watchdog
}  // namespace verino
#endif

namespace verino {
// "power-on", "pin", "software", "watchdog", "panic", "brownout", "sleep", "other"
inline const char* reset_name(Reset r) {
  switch (r) {
    case Reset::PowerOn: return "power-on";
    case Reset::Pin: return "pin";
    case Reset::Software: return "software";
    case Reset::Watchdog: return "watchdog";
    case Reset::Panic: return "panic";
    case Reset::Brownout: return "brownout";
    case Reset::Sleep: return "sleep";
    default: return "other";
  }
}
}  // namespace verino
