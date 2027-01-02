// Verino settings (opt-in: #include <verino_settings.h>). Apache-2.0.
//
// A small key-value store that survives a reset and a power cycle: calibration, thresholds, a device name.
//   vr::Settings cfg{"app"};                       // a namespace, 1..15 characters
//   cfg.set("offset_c", 0.4f);                     // any trivially copyable value, structs included
//   float off = cfg.get<float>("offset_c").value_or(0.0f);
//   cfg.set_str("name", "greenhouse-1");
//
// ESP32: ESP-IDF's NVS in the `nvs` partition (wear levelling, power-loss safe; every set is committed).
// Native: in memory; native::reset() erases it; another Settings object with the same name sees earlier values
// (a reboot). STM32 (F4, F1, G0, L4): a log-structured store in the last two flash areas (backends/stm32_settings.ipp:
// power-loss safe, up to 1 KB per value; a full area is compacted into the other one, up to 2 s on F4 once in a while). nRF52: the same store in the last
// four flash pages (2 x 8 KB); NuMicro M031/M032: in the last 32 pages (2 x 8 KB, 0.3 s to erase one).
// Values are stored as bytes with their size: get<T> returns nothing when the key is absent or was stored
// with another size or as a string. Keys are 1..15 characters. Header-only on purpose, like verino_net.h:
// only programs that include it link the NVS code.
#pragma once
#include "verino.h"

#include <cstring>
#include <optional>
#include <type_traits>


namespace verino {

namespace detail {
inline bool settings_name_ok(const char* s) { return s && s[0] && strlen(s) <= 15; }
}  // namespace detail
}  // namespace verino

// Per backend, raw byte records (kind 0 = value, 1 = string with its NUL):
//   Err settings_put(void*& handle, ns, key, kind, data, n);
//   size_t settings_read(void*& handle, ns, key, kind, out, cap);   // stored size; 0 = absent or other kind
//   Err settings_erase(void*& handle, ns, key);                      // key nullptr: the whole namespace
#if defined(ESP_PLATFORM)
#include "backends/espidf_settings.ipp"
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21)
#include "backends/stm32_settings.ipp"
#else
namespace verino::detail {
Err settings_put(void*& handle, const char* ns, const char* key, uint8_t kind, const void* data, size_t n);
size_t settings_read(void*& handle, const char* ns, const char* key, uint8_t kind, void* out, size_t cap);
Err settings_erase(void*& handle, const char* ns, const char* key);
}  // namespace verino::detail
#endif

namespace verino {

class Settings {
 public:
  explicit Settings(const char* name) : ns_(name) {}
  Settings(const Settings&) = delete;
  Settings& operator=(const Settings&) = delete;

  template <class T>
  Err set(const char* key, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>, "vr::Settings stores bytes: use numbers or structs of plain fields");
    if (!ok(key)) return Err::Invalid;
    return detail::settings_put(h_, ns_, key, 0, &v, sizeof(T));
  }
  template <class T>
  std::optional<T> get(const char* key) {
    static_assert(std::is_trivially_copyable_v<T>, "vr::Settings stores bytes: use numbers or structs of plain fields");
    if (!ok(key)) return std::nullopt;
    T v;
    if (detail::settings_read(h_, ns_, key, 0, &v, sizeof(T)) != sizeof(T)) return std::nullopt;
    return v;
  }
  Err set_str(const char* key, const char* s) {
    if (!ok(key) || !s) return Err::Invalid;
    return detail::settings_put(h_, ns_, key, 1, s, strlen(s) + 1);
  }
  // true and the text in out when the key holds a string that fits (with its NUL) in n bytes.
  bool get_str(const char* key, char* out, size_t n) {
    if (!ok(key) || !out || !n) return false;
    size_t len = detail::settings_read(h_, ns_, key, 1, out, n);
    if (len == 0 || len > n) {
      out[0] = 0;
      return false;
    }
    return true;
  }
  bool has(const char* key) {
    if (!ok(key)) return false;
    return detail::settings_read(h_, ns_, key, 0, nullptr, 0) || detail::settings_read(h_, ns_, key, 1, nullptr, 0);
  }
  Err erase(const char* key) { return ok(key) ? detail::settings_erase(h_, ns_, key) : Err::Invalid; }
  Err erase_all() { return detail::settings_name_ok(ns_) ? detail::settings_erase(h_, ns_, nullptr) : Err::Invalid; }

 private:
  bool ok(const char* key) const {
    if (detail::settings_name_ok(ns_) && detail::settings_name_ok(key)) return true;
    log::error("settings: names are 1..15 characters (namespace '%s', key '%s')", ns_ ? ns_ : "", key ? key : "");
    return false;
  }
  const char* ns_;
  void* h_ = nullptr;   // backend handle, opened on first use
};

}  // namespace verino
