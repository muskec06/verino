// vr::Settings on ESP-IDF (NVS), included by verino_settings.h only, so other programs do not link NVS.
#pragma once
#include "esp_err.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace verino::detail {

inline bool settings_flash_ready() {
  static bool ready = false;
  if (ready) return true;
  esp_err_t e = nvs_flash_init();
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    // ESP-IDF's advice: the partition is full or from a newer format; erasing loses the stored settings.
    log::warn("settings: NVS partition %s, erased", e == ESP_ERR_NVS_NO_FREE_PAGES ? "full" : "of a newer format");
    nvs_flash_erase();
    e = nvs_flash_init();
  }
  if (e != ESP_OK) {
    log::error("settings: NVS init failed (%s)", esp_err_to_name(e));
    return false;
  }
  ready = true;
  return true;
}

inline bool settings_open(void*& handle, const char* ns) {
  if (handle) return true;
  if (!settings_flash_ready()) return false;
  nvs_handle_t h = 0;
  esp_err_t e = nvs_open(ns, NVS_READWRITE, &h);
  if (e != ESP_OK) {
    log::error("settings: cannot open '%s' (%s)", ns, esp_err_to_name(e));
    return false;
  }
  handle = reinterpret_cast<void*>(uintptr_t(h));
  return true;
}

inline nvs_handle_t settings_h(void* handle) { return nvs_handle_t(reinterpret_cast<uintptr_t>(handle)); }

inline Err settings_put(void*& handle, const char* ns, const char* key, uint8_t kind, const void* data, size_t n) {
  if (!settings_open(handle, ns)) return Err::Invalid;
  nvs_handle_t h = settings_h(handle);
  esp_err_t e = kind ? nvs_set_str(h, key, static_cast<const char*>(data)) : nvs_set_blob(h, key, data, n);
  if (e == ESP_ERR_NVS_TYPE_MISMATCH) {   // the key held the other kind: replace it
    nvs_erase_key(h, key);
    e = kind ? nvs_set_str(h, key, static_cast<const char*>(data)) : nvs_set_blob(h, key, data, n);
  }
  if (e == ESP_OK) e = nvs_commit(h);
  if (e != ESP_OK) log::error("settings: cannot store '%s' (%s)", key, esp_err_to_name(e));
  return e == ESP_OK ? Err::Ok : Err::Invalid;
}

inline size_t settings_read(void*& handle, const char* ns, const char* key, uint8_t kind, void* out, size_t cap) {
  if (!settings_open(handle, ns)) return 0;
  nvs_handle_t h = settings_h(handle);
  size_t len = 0;
  esp_err_t e = kind ? nvs_get_str(h, key, nullptr, &len) : nvs_get_blob(h, key, nullptr, &len);
  if (e != ESP_OK || len == 0) return 0;   // absent, or stored as the other kind (type mismatch)
  if (out && len <= cap) {
    size_t got = cap;
    e = kind ? nvs_get_str(h, key, static_cast<char*>(out), &got) : nvs_get_blob(h, key, out, &got);
    if (e != ESP_OK) return 0;
  }
  return len;
}

inline Err settings_erase(void*& handle, const char* ns, const char* key) {
  if (!settings_open(handle, ns)) return Err::Invalid;
  nvs_handle_t h = settings_h(handle);
  esp_err_t e = key ? nvs_erase_key(h, key) : nvs_erase_all(h);
  if (e == ESP_ERR_NVS_NOT_FOUND) e = ESP_OK;
  if (e == ESP_OK) e = nvs_commit(h);
  return e == ESP_OK ? Err::Ok : Err::Invalid;
}

}  // namespace verino::detail
