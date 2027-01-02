// Verino sleep (opt-in: #include <verino_sleep.h>). Apache-2.0.
//
//   if (vr::sleep::reason() == vr::sleep::Wake::Timer) ...       // why this start or the last light sleep ended
//   vr::sleep::light(5000, pins::BTN, false);                      // up to 5 s, or until BTN is low; RAM and pins kept
//   vr::sleep::deep(60000, pins::BTN, false);                      // off for 60 s (or until BTN low), then VR_APP again
//   VR_KEEP uint32_t boots;                                         // survives deep sleep (RTC memory), not power-off
//
// light(): the CPU stops, timers and peripherals keep their state; returns how it ended. deep(): RAM is lost
// except VR_KEEP variables; the chip restarts at VR_APP. A wake pin must be an RTC GPIO for deep sleep on
// ESP32/S2/S3 (GPIO 0, 2, 4, 12-15, 25-27, 32-39 on ESP32); on C3/C6/H2 a low-power GPIO (C3: 0-5).
// A wake pin already at wake_level ends the sleep at once: wait for a button's release first.
// Native: light() moves the simulated clock (a driven wake pin ends it early); deep() records the request
// (native::deep_sleep_ms) and returns Err::Ok, so a test can check it. STM32 F1, F4, L4, G4, G0 and C0: light() is STOP mode (RTC
// wake-up timer from the LSI, any pin through EXTI), deep() is STANDBY (RTC or PA0; F4 and F1 rising only), no VR_KEEP
// (backends/stm32_sleep.ipp).
// Header-only, like verino_net.h: only programs that include it link the sleep code.
#pragma once
#include "verino.h"


namespace verino::sleep {
enum class Wake : uint8_t { PowerOn, Timer, Pin, Other };   // PowerOn: not from sleep (power, reset, flash)
constexpr uint32_t kNoTimer = 0;                            // ms = 0: no timer wake-up, only the pin
}  // namespace verino::sleep

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#include "esp_idf_version.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "soc/soc_caps.h"
#define VR_KEEP RTC_DATA_ATTR

namespace verino::sleep {
namespace detail_esp {
inline Wake from_cause(esp_sleep_wakeup_cause_t c) {
  switch (c) {
    case ESP_SLEEP_WAKEUP_TIMER: return Wake::Timer;
    case ESP_SLEEP_WAKEUP_EXT0:
    case ESP_SLEEP_WAKEUP_EXT1:
    case ESP_SLEEP_WAKEUP_GPIO: return Wake::Pin;
    case ESP_SLEEP_WAKEUP_UNDEFINED: return Wake::PowerOn;
    default: return Wake::Other;
  }
}
inline void clear() { esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL); }
}  // namespace detail_esp

inline Wake reason() { return detail_esp::from_cause(esp_sleep_get_wakeup_cause()); }

inline Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false) {
  detail_esp::clear();
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;   // nothing would wake it
  if (ms) esp_sleep_enable_timer_wakeup(uint64_t(ms) * 1000);
  if (wake_pin != kNoPin) {
    if (gpio_wakeup_enable(gpio_num_t(wake_pin), wake_level ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL) != ESP_OK)
      return Err::Invalid;
    esp_sleep_enable_gpio_wakeup();
  }
  esp_err_t e = esp_light_sleep_start();
  if (wake_pin != kNoPin) gpio_wakeup_disable(gpio_num_t(wake_pin));
  return e == ESP_OK ? Err::Ok : Err::Busy;   // Busy: a wake-up was already pending, or Wi-Fi kept it awake
}

// Does not return on success. Err::Invalid: no wake source, or the pin cannot wake the chip from deep sleep.
inline Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false) {
  detail_esp::clear();
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
  if (ms) esp_sleep_enable_timer_wakeup(uint64_t(ms) * 1000);
  if (wake_pin != kNoPin) {
#if SOC_PM_SUPPORT_EXT0_WAKEUP
    if (!rtc_gpio_is_valid_gpio(gpio_num_t(wake_pin))) {
      log::error("sleep: GPIO%u is not an RTC GPIO and cannot wake the chip from deep sleep", unsigned(wake_pin));
      return Err::Invalid;
    }
    esp_sleep_enable_ext0_wakeup(gpio_num_t(wake_pin), wake_level ? 1 : 0);
    // the digital pull-ups are off in deep sleep: hold the idle level with the RTC pull resistor
    if (wake_level) { rtc_gpio_pullup_dis(gpio_num_t(wake_pin)); rtc_gpio_pulldown_en(gpio_num_t(wake_pin)); }
    else { rtc_gpio_pulldown_dis(gpio_num_t(wake_pin)); rtc_gpio_pullup_en(gpio_num_t(wake_pin)); }
#elif SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP
#if ESP_IDF_VERSION_MAJOR >= 6   // renamed in ESP-IDF 6
    if (esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(1ull << wake_pin, wake_level ? ESP_GPIO_WAKEUP_GPIO_HIGH
                                                                       : ESP_GPIO_WAKEUP_GPIO_LOW) != ESP_OK) {
#else
    if (esp_deep_sleep_enable_gpio_wakeup(1ull << wake_pin, wake_level ? ESP_GPIO_WAKEUP_GPIO_HIGH
                                                                       : ESP_GPIO_WAKEUP_GPIO_LOW) != ESP_OK) {
#endif
      log::error("sleep: GPIO%u cannot wake the chip from deep sleep", unsigned(wake_pin));
      return Err::Invalid;
    }
#else
    log::error("sleep: this chip has no pin wake-up from deep sleep in Verino yet");
    return Err::Invalid;
#endif
  }
  esp_deep_sleep_start();
}
}  // namespace verino::sleep

#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#include "backends/stm32_sleep.ipp"

#elif defined(VR_BACKEND_MCUX)
#error "vr::sleep is not on the i.MX RT yet (it has no backend there)"

#elif defined(VR_BACKEND_SAMD21)
// SAM D21 (backends/samd21.cpp): both are STANDBY, the lowest mode of the chip, woken by the RTC or by the pin's level. The RTC counts the 32.768 kHz crystal;
// in the first second after power-on, or on a board without one, the RC oscillator (off by up to 5 % at 3.3 V). Edges on other pins are not seen meanwhile; the
// wake pin shares its interrupt line with others (Err::Busy when one of them has it, Err::Invalid on PA8, which has none). deep() restarts the chip afterwards,
// as the other chips do. All RAM is retained, so VR_KEEP variables survive both; they are zero after power-on (an initial value written in the code is ignored).
// deep() goes through the board's bootloader, which has RAM of its own: VR_KEEP is not checked behind one yet.
#define VR_KEEP __attribute__((section(".noinit")))

namespace verino::sleep {
Wake reason();
Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
}  // namespace verino::sleep

#elif defined(VR_BACKEND_NUMICRO)
// NuMicro M031/M032 (backends/numicro.cpp): both are the chip's Power-down mode, the lowest it has: every clock but the 38.4 kHz RC oscillator
// stops. A timer on that oscillator wakes it (the first sleep takes one of the four vr::Timers; Err::Busy when none is left), or the pin's
// interrupt. The oscillator is measured against the 48 MHz one before a sleep, once a minute, which takes 3 ms. vr::Timer and Pwm stand still
// meanwhile. deep() restarts the chip afterwards, as the other chips do. All RAM is retained, so VR_KEEP variables survive both; they are zero
// after power-on (an initial value written in the code is ignored). The chip has no pull-down: a pin that wakes on high needs its own.
#define VR_KEEP __attribute__((section(".noinit")))

namespace verino::sleep {
Wake reason();
Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
}  // namespace verino::sleep

#elif defined(VR_BACKEND_NRF52)
// nRF52 (backends/nrf52.cpp): light() is System ON idle with the clocks off, woken by RTC2 or the pin's SENSE. deep() with
// ms = 0 is System OFF, woken by the pin; System OFF has no timer, so deep() with a time idles in System ON for it (more
// current than System OFF: about that of light()) and then restarts the chip, as the other chips do. All RAM is retained,
// so VR_KEEP variables survive both; they are zero after power-on (an initial value written in the code is ignored).
#define VR_KEEP __attribute__((section(".noinit")))

namespace verino::sleep {
Wake reason();
Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
}  // namespace verino::sleep

#else   // native
#define VR_KEEP

namespace verino::sleep {
Wake reason();
Err light(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
Err deep(uint32_t ms, PinId wake_pin = kNoPin, bool wake_level = false);
}  // namespace verino::sleep
#endif
