// OTA example: version 1 downloads a new image with ESP-IDF's esp_https_ota, restarts into it, and the new
// version marks itself valid once it has checked that it works (here: the network came up). Without that
// mark the bootloader returns to the previous image at the next reset (rollback protection).
#include <verino.h>
#include <verino_net.h>

#include "esp_crt_bundle.h"
#include "esp_https_ota.h"
#include "esp_ota_ops.h"
#include "esp_system.h"

#ifndef APP_VERSION
#define APP_VERSION 1
#endif
#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

namespace {
bool update(const char* url) {
  esp_http_client_config_t http = {};
  http.url = url;
  http.timeout_ms = 10000;
  if (strncmp(url, "https:", 6) == 0) http.crt_bundle_attach = esp_crt_bundle_attach;   // public CAs
  esp_https_ota_config_t ota = {};
  ota.http_config = &http;
  uint32_t t0 = vr::millis();
  esp_err_t e = esp_https_ota(&ota);
  if (e != ESP_OK) {
    vr::log::error("OTA failed: %s", esp_err_to_name(e));
    return false;
  }
  vr::log::info("OTA downloaded in %u ms, restarting", unsigned(vr::millis() - t0));
  return true;
}
}  // namespace

VR_APP() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  vr::log::info("OTA version %d running from %s", APP_VERSION, running->label);
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("OTA no network");

  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();   // the checks a real product needs go before this line
    vr::log::info("OTA version %d marked valid", APP_VERSION);
  }

  if (APP_VERSION < 2 && OTA_URL[0]) {
    if (update(OTA_URL)) {
      vr::delay_ms(100);
      esp_restart();
    }
  }
  vr::log::info("OTA version %d up to date", APP_VERSION);
  for (;;) vr::delay_ms(1000);
}
