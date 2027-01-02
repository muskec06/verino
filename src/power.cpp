// vr::power (verino_power.h): each chip's supply detector behind the same words. Apache-2.0.
// Sources: STM32 data sheets, "Embedded reset and power control block characteristics" (the falling levels, typical), and the reference manuals' PWR
// chapters; nRF52840 Product Specification 5.3.1.6 and 5.3.4; M031/M032 TRM, SYS_BODCTL; ESP-IDF's brownout.c, brownout_hal.h and Kconfig.power.
#define VR_POWER_IMPL 1   // the handler is the including program's
#include "verino_power.h"

#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32C3)
#define VR_POWER_ESP 1
#include "esp_private/brownout.h"
#include "esp_private/rtc_ctrl.h"
#include "hal/brownout_hal.h"
#include "hal/brownout_ll.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/rtc_cntl_struct.h"
#endif
#elif defined(VR_BACKEND_NRF52)
#include "nrf.h"
#elif defined(VR_BACKEND_NUMICRO)
#include "NuMicro.h"
#elif defined(VR_BACKEND_SAMD21)
#include "samd21g18a.h"
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#include "vr_hal.h"
#if defined(STM32F1) || defined(STM32F4) || defined(STM32F7) || defined(STM32L4) || defined(STM32G4) || defined(STM32H7) || (defined(STM32G0) && defined(PWR_PVD_SUPPORT))
#define VR_POWER_PVD 1
#endif
#elif !defined(VR_BACKEND_MCUX)
#define VR_POWER_NATIVE 1
#include "verino_native.h"
#endif

namespace verino::power {
namespace {
enum class State : uint8_t { Off, Armed, Low };
volatile State g_state = State::Off;
volatile bool g_fell = false;
uint32_t g_looked = 0, g_mv = 0;
void (*g_call)() = nullptr;

// What a chip has to offer, below:
//   uint32_t pick(mv)   remembers the setting, returns its level or 0
//   void arm(first)     the detector at that level, its interrupt on; first: it was off
//   void pause()        after a fall, from the interrupt: until the next arm()
//   bool is_low()       below the level now? Called while armed, or paused
//   void stop()

void fire();

#if defined(VR_POWER_PVD)
#if defined(STM32F1)
constexpr uint16_t kMv[] = {2080, 2180, 2280, 2380, 2480, 2580, 2680, 2780};
#elif defined(STM32H7)
constexpr uint16_t kMv[] = {1860, 2010, 2150, 2310, 2450, 2610, 2760};
#elif defined(STM32L4) || defined(STM32G4) || defined(STM32G0)
constexpr uint16_t kMv[] = {2050, 2200, 2360, 2520, 2640, 2810, 2900};
#else   // F4, F7
constexpr uint16_t kMv[] = {2040, 2190, 2350, 2510, 2660, 2820, 2930, 3030};
#endif
constexpr uint32_t kLevel[] = {PWR_PVDLEVEL_0, PWR_PVDLEVEL_1, PWR_PVDLEVEL_2, PWR_PVDLEVEL_3, PWR_PVDLEVEL_4, PWR_PVDLEVEL_5, PWR_PVDLEVEL_6,
#if defined(STM32F1) || defined(STM32F4) || defined(STM32F7)
                               PWR_PVDLEVEL_7
#endif
};
#if defined(STM32L4) || defined(STM32G4)
constexpr IRQn_Type kIrq = PVD_PVM_IRQn;
#elif defined(STM32G0B1xx) || defined(STM32G0C1xx)
constexpr IRQn_Type kIrq = PVD_VDDIO2_IRQn;
#else
constexpr IRQn_Type kIrq = PVD_IRQn;
#endif
uint8_t g_level;

uint32_t pick(uint32_t mv) {
  for (g_level = 0; g_level < sizeof(kMv) / sizeof(kMv[0]); ++g_level)
    if (kMv[g_level] >= mv) return kMv[g_level];
  return 0;
}
void clear() {
#if defined(STM32G0)
  __HAL_PWR_PVD_EXTI_CLEAR_RISING_FLAG();
#else
  __HAL_PWR_PVD_EXTI_CLEAR_FLAG();
#endif
}
void arm(bool first) {   // PVDO rises when VDD falls through the level
  if (!first) return;   // it never stopped: PVDO follows the supply by itself
#if defined(__HAL_RCC_PWR_CLK_ENABLE)
  __HAL_RCC_PWR_CLK_ENABLE();
#endif
  PWR_PVDTypeDef d = {};
  d.PVDLevel = kLevel[g_level];
  d.Mode = PWR_PVD_MODE_IT_RISING;
#if defined(STM32G0)
  HAL_PWREx_ConfigPVD(&d);
  HAL_PWREx_EnablePVD();
#else
  HAL_PWR_ConfigPVD(&d);
  HAL_PWR_EnablePVD();
#endif
  delay_us(100);
  clear();
  HAL_NVIC_SetPriority(kIrq, 5, 0);
  HAL_NVIC_EnableIRQ(kIrq);
}
void pause() {}
bool is_low() { return __HAL_PWR_GET_FLAG(PWR_FLAG_PVDO); }
void stop() {
  HAL_NVIC_DisableIRQ(kIrq);
#if defined(STM32G0)
  HAL_PWREx_DisablePVD();
#else
  HAL_PWR_DisablePVD();
#endif
}

#elif defined(VR_BACKEND_NRF52)
uint32_t g_pofcon;
uint32_t pick(uint32_t mv) {
  const uint32_t step = mv <= 1700u ? 0u : (mv - 1700u + 99u) / 100u;   // 1.7 V is setting 4, 2.8 V setting 15
  if (step > 11u) return 0;
  g_pofcon = POWER_POFCON_POF_Enabled << POWER_POFCON_POF_Pos | (4u + step) << POWER_POFCON_THRESHOLD_Pos;
  return 1700u + 100u * step;
}
// The chip has no bit for "low now": the comparator, switched on below its level, raises the event again.
bool is_low() {
  if (NRF_POWER->INTENSET & POWER_INTENSET_POFWARN_Msk) return false;   // armed: the event itself tells
  NRF_POWER->EVENTS_POFWARN = 0;
  NRF_POWER->POFCON = g_pofcon;
  delay_us(100);
  const bool low = NRF_POWER->EVENTS_POFWARN;
  NRF_POWER->POFCON = 0;
  return low;
}
void arm(bool) {
  NRF_POWER->EVENTS_POFWARN = 0;
  NRF_POWER->POFCON = g_pofcon;
  NRF_POWER->INTENSET = POWER_INTENSET_POFWARN_Msk;
  NVIC_SetPriority(POWER_CLOCK_IRQn, 3);
  NVIC_EnableIRQ(POWER_CLOCK_IRQn);
  delay_us(100);   // low already: the interrupt has come
}
void pause() {   // on, the comparator would keep the flash controller from writing (5.3.1.6)
  NRF_POWER->INTENCLR = POWER_INTENCLR_POFWARN_Msk;
  NRF_POWER->POFCON = 0;
}
void stop() { pause(); }

#elif defined(VR_BACKEND_SAMD21)
// BOD33: 1.437 V and 34 mV a step (data sheet table 36-23, typical; 1.5 to 3.3 V here). As a warning it no longer resets the chip below 1.7 V, as it does by
// the factory's fuses; the power-on reset still does.
uint32_t g_level;
uint32_t pick(uint32_t mv) {
  if (mv < 1500u) mv = 1500u;
  g_level = (mv - 1437u + 33u) / 34u;
  return g_level > 54u ? 0u : 1437u + g_level * 34u;
}
bool is_low() { return SYSCTRL_REGS->SYSCTRL_PCLKSR & SYSCTRL_PCLKSR_BOD33DET_Msk; }
void arm(bool first) {
  if (!first) return;   // it never stopped
  const uint32_t set = SYSCTRL_BOD33_LEVEL(g_level) | SYSCTRL_BOD33_ACTION_INTERRUPT | SYSCTRL_BOD33_HYST_Msk | SYSCTRL_BOD33_RUNSTDBY_Msk;
  SYSCTRL_REGS->SYSCTRL_BOD33 = set;
  SYSCTRL_REGS->SYSCTRL_BOD33 = set | SYSCTRL_BOD33_ENABLE_Msk;
  for (uint32_t n = 0; n < 1000u && !(SYSCTRL_REGS->SYSCTRL_PCLKSR & SYSCTRL_PCLKSR_B33SRDY_Msk); ++n) {
  }
  delay_us(10);
  SYSCTRL_REGS->SYSCTRL_INTFLAG = SYSCTRL_INTFLAG_BOD33DET_Msk;
  SYSCTRL_REGS->SYSCTRL_INTENSET = SYSCTRL_INTENSET_BOD33DET_Msk;
  NVIC_SetPriority(SYSCTRL_IRQn, 2);
  NVIC_EnableIRQ(SYSCTRL_IRQn);
}
void pause() {}
void stop() {
  NVIC_DisableIRQ(SYSCTRL_IRQn);
  SYSCTRL_REGS->SYSCTRL_BOD33 = 0;
}

#elif defined(VR_BACKEND_NUMICRO)
uint32_t g_level;
void bodctl(uint32_t clear, uint32_t set) {   // BODIF is written 1 to clear it: never by chance
  NoIrq lock;
  SYS_UnlockReg();
  SYS->BODCTL = (SYS->BODCTL & ~(clear | SYS_BODCTL_BODIF_Msk)) | set;
  SYS_LockReg();
}
uint32_t pick(uint32_t mv) {
  g_level = mv > 2000u ? SYS_BODCTL_BODVL_2_5V : SYS_BODCTL_BODVL_2_0V;
  return mv > 2500u ? 0u : mv > 2000u ? 2500u : 2000u;
}
void arm(bool first) {
  if (!first) return;   // it never stopped: BODOUT follows the supply by itself
  bodctl(SYS_BODCTL_BODRSTEN_Msk | SYS_BODCTL_BODVL_Msk, g_level | SYS_BODCTL_BODEN_Msk);
  delay_us(2000);   // the detector starts, and its de-glitch time
  bodctl(0, SYS_BODCTL_BODIF_Msk);
  NVIC_SetPriority(BOD_IRQn, 2);
  NVIC_EnableIRQ(BOD_IRQn);
}
void pause() {}
bool is_low() { return SYS->BODCTL & SYS_BODCTL_BODOUT_Msk; }
void stop() {
  NVIC_DisableIRQ(BOD_IRQn);
  bodctl(SYS_BODCTL_BODEN_Msk, 0);
}

#elif defined(VR_POWER_ESP)
#if defined(CONFIG_IDF_TARGET_ESP32)
constexpr struct { uint16_t mv; uint8_t set; } kLevels[] = {{2430, 0}, {2480, 1}, {2580, 2}, {2620, 3}, {2670, 4}, {2700, 5}, {2770, 6}, {2800, 7}};
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr struct { uint16_t mv; uint8_t set; } kLevels[] = {{2510, 7}, {2640, 6}, {2760, 5}, {2920, 4}, {3100, 3}, {3270, 2}};
#else
constexpr struct { uint16_t mv; uint8_t set; } kLevels[] = {{2440, 7}, {2560, 6}, {2670, 5}, {2840, 4}, {2980, 3}, {3190, 2}, {3300, 1}};
#endif
uint8_t g_set;
bool g_ours = false;

uint32_t pick(uint32_t mv) {   // the lowest one is for the reset
  for (size_t i = 1; i < sizeof(kLevels) / sizeof(kLevels[0]); ++i)
    if (kLevels[i].mv >= mv) { g_set = kLevels[i].set; return kLevels[i].mv; }
  return 0;
}
// The flash and the radio stay on at the warning, unlike with ESP-IDF's settings: the app is about to write.
void detector(bool warning) {
  brownout_hal_config_t c = {};
  c.threshold = warning ? g_set : kLevels[0].set;
  c.enabled = true;
  c.reset_enabled = c.flash_power_down = c.rf_power_down = !warning;
  brownout_hal_config(&c);
}
void isr(void*) {
  brownout_ll_intr_clear();
  fire();
}
void pause() {
  brownout_ll_intr_enable(false);
  detector(false);
}
void arm(bool) {
  if (!g_ours) {
    esp_brownout_disable();   // ESP-IDF's handler, which restarts the chip
    rtc_isr_register(isr, nullptr, RTC_CNTL_BROWN_OUT_INT_ENA_M, 0);
    g_ours = true;
  }
  detector(true);
  delay_us(100);
  brownout_ll_intr_clear();   // the level is raised while it is low: a low supply sets it again
  brownout_ll_intr_enable(true);
  delay_us(100);
}
bool is_low() {
  if (RTCCNTL.int_ena.rtc_brown_out) return false;   // armed: the interrupt itself tells
  detector(true);
  delay_us(100);
  const bool low = RTCCNTL.brown_out.det;
  detector(false);
  return low;
}
void stop() {
  if (!g_ours) return;
  brownout_ll_intr_enable(false);
  rtc_isr_deregister(isr, nullptr);
  g_ours = false;
  esp_brownout_init();
}

#elif defined(VR_POWER_NATIVE)
uint32_t g_native = 3300;
uint32_t pick(uint32_t mv) {
  const uint32_t up = mv <= 2000u ? 2000u : (mv + 99u) / 100u * 100u;
  return up > 3000u ? 0u : up;
}
void arm(bool) {}
void pause() {}
bool is_low() { return g_native < g_mv; }
void stop() {}

#else   // no detector, or none yet
uint32_t pick(uint32_t) { return 0; }
void arm(bool) {}
[[maybe_unused]] void pause() {}
bool is_low() { return false; }
void stop() {}
#endif

[[maybe_unused]] void fire() {
  if (g_state != State::Armed) return;
  g_state = State::Low;
  g_fell = true;
  pause();
  if (g_call) g_call();
}

void start() {
  const bool first = g_state == State::Off;
  g_state = State::Armed;   // before arm(): with a low supply the interrupt comes at once
  arm(first);
  if (is_low()) {
    NoIrq lock;
    fire();
  }
}
}  // namespace

#if defined(VR_BACKEND_NRF52)
extern "C" void vr_power_irq() {
  NRF_POWER->EVENTS_POFWARN = 0;
  fire();
}
#elif defined(VR_BACKEND_NUMICRO)
extern "C" void vr_power_irq() {   // BODIF: through the level, down or up
  bodctl(0, SYS_BODCTL_BODIF_Msk);
  if (is_low()) fire();
}
#elif defined(VR_BACKEND_SAMD21)
extern "C" void vr_power_irq() {
  SYSCTRL_REGS->SYSCTRL_INTFLAG = SYSCTRL_INTFLAG_BOD33DET_Msk;
  fire();
}
#elif defined(VR_POWER_PVD)
extern "C" void vr_power_irq() {
  clear();
  fire();
}
#endif

Err warn(uint32_t mv, void (*on_fall)()) {
  off();
  const uint32_t level = pick(mv);
  if (level == 0) return Err::Invalid;
  g_mv = level;
  g_call = on_fall;
  g_fell = false;
  start();
  return Err::Ok;
}

bool fell() {
  const uint32_t now = millis();
  if (g_fell) {
    g_fell = false;
    g_looked = now;
    return true;
  }
  if (g_state == State::Low && now - g_looked >= 1000u) {
    g_looked = now;
    if (!is_low()) start();
  }
  return false;
}

bool low() { return g_state == State::Low; }
uint32_t level_mv() { return g_state == State::Off ? 0u : g_mv; }

void off() {
  if (g_state == State::Off) return;
  stop();
  g_state = State::Off;
  g_fell = false;
}
}  // namespace verino::power

#if defined(VR_POWER_NATIVE)
namespace verino::native {
void set_supply_mv(uint32_t mv) {
  power::g_native = mv;
  if (power::g_state == power::State::Armed && power::is_low()) power::fire();
}
}  // namespace verino::native
#endif
