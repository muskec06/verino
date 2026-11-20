// Network example: bring the network up with one call, then use ESP-IDF's HTTP client as usual.
// On hardware that is Wi-Fi; in the simulator it is the emulated Ethernet. The code below does not change.
#include <verino.h>
#include <verino_net.h>

#include "esp_http_client.h"

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

namespace {
volatile bool g_changed = false;

void get(const char* url) {
  char body[64] = {};
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.timeout_ms = 3000;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (esp_http_client_open(c, 0) != ESP_OK) {
    vr::log::error("NET http %s: cannot connect", url);
  } else {
    esp_http_client_fetch_headers(c);
    int n = esp_http_client_read(c, body, sizeof(body) - 1);
    if (n > 0 && body[n - 1] == '\n') body[n - 1] = 0;
    vr::log::info("NET http %d %s", esp_http_client_get_status_code(c), body);
  }
  esp_http_client_cleanup(c);
}
}  // namespace

VR_APP() {
  vr::net::on_change([](bool) { g_changed = true; });
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("NET no network");
  g_changed = false;   // the first "up" came during begin()
  vr::log::info("NET up %s via %s", vr::net::ip(), vr::net::link());
  get(NET_URL);
  vr::Every every{5000};
  for (;;) {
    if (g_changed) {
      g_changed = false;
      vr::log::info("NET %s", vr::net::up() ? "back" : "lost");
    }
    if (every && vr::net::up()) get(NET_URL);
    vr::delay_ms(10);
  }
}
