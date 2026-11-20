// vr::net on ESP-IDF, included by verino_net.h only (D-050): Wi-Fi station on hardware, the emulated
// OpenCores Ethernet in a simulation build (CONFIG_ETH_USE_OPENETH, Tezgah/QEMU).
// Header-only on purpose: a .cpp in the library would make every ESP32 program link ESP-IDF's Wi-Fi
// component, whose start-up code is kept even when unused (+2.5 KB flash, +48 B RAM on weather).
// Only programs that include verino_net.h pay for the network.
#pragma once
#include <atomic>
#include <cstring>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#if defined(CONFIG_ETH_USE_OPENETH)
#include "esp_eth.h"
#else
#include "esp_wifi.h"
#include "nvs_flash.h"
#endif

namespace verino::net {
namespace detail_esp {
inline std::atomic<bool> g_up{false};
inline bool g_started = false;
inline char g_ip[16] = "";
inline ChangeCallback g_cb = nullptr;
inline void* g_ctx = nullptr;
inline StaticEventGroup_t g_events_mem;
inline EventGroupHandle_t g_events = nullptr;
constexpr EventBits_t kGotIp = 1;

inline void set_up(bool up) {
  if (g_up.exchange(up) == up) return;
  if (!up) g_ip[0] = 0;
  if (g_cb) g_cb(up, g_ctx);
}

inline void on_got_ip(void*, esp_event_base_t, int32_t, void* data) {
  auto* e = static_cast<ip_event_got_ip_t*>(data);
  esp_ip4addr_ntoa(&e->ip_info.ip, g_ip, sizeof(g_ip));
  set_up(true);
  xEventGroupSetBits(g_events, kGotIp);
}

// Down at once when the link drops (access point gone, cable out): ESP-IDF's "IP lost" event comes only
// after CONFIG_ESP_NETIF_IP_LOST_TIMER_INTERVAL (120 s by default). The address returns with "got IP".
inline void on_link_down() {
  if (g_up) log::info("net: link down");
  set_up(false);
  xEventGroupClearBits(g_events, kGotIp);
}

inline void on_lost_ip(void*, esp_event_base_t, int32_t, void*) { on_link_down(); }

#if defined(CONFIG_ETH_USE_OPENETH)
constexpr const char* kLink = "ethernet (sim)";

inline Err start_link(const Wifi&) {
  esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
  esp_netif_t* netif = esp_netif_new(&cfg);
  eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
  eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
  phy_cfg.autonego_timeout_ms = 100;
  esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_cfg), esp_eth_phy_new_generic(&phy_cfg));
  esp_eth_handle_t h = nullptr;
  if (esp_eth_driver_install(&eth_cfg, &h) != ESP_OK) {
    log::error("net: Ethernet driver failed (is this the QEMU build with -nic user,model=open_eth?)");
    return Err::Invalid;
  }
  esp_netif_attach(netif, esp_eth_new_netif_glue(h));
  esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_got_ip, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, on_lost_ip, nullptr);
  esp_event_handler_register(ETH_EVENT, ETHERNET_EVENT_DISCONNECTED,
                             [](void*, esp_event_base_t, int32_t, void*) { on_link_down(); }, nullptr);
  return esp_eth_start(h) == ESP_OK ? Err::Ok : Err::Invalid;
}
#else
constexpr const char* kLink = "wifi";

inline void on_wifi(void*, esp_event_base_t, int32_t id, void*) {
  if (id == WIFI_EVENT_STA_DISCONNECTED) on_link_down();
  if (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED) esp_wifi_connect();   // keeps retrying
}

Err start_link(const Wifi& wifi) {
  if (!wifi.ssid || !wifi.ssid[0]) {
    log::error("net: no Wi-Fi SSID (pass it from the environment at build time)");
    return Err::Invalid;
  }
  esp_err_t e = nvs_flash_init();   // the Wi-Fi driver keeps calibration data in NVS
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&init) != ESP_OK) return Err::Invalid;
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_got_ip, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, on_lost_ip, nullptr);
  wifi_config_t cfg = {};
  strncpy(reinterpret_cast<char*>(cfg.sta.ssid), wifi.ssid, sizeof(cfg.sta.ssid) - 1);
  if (wifi.password) strncpy(reinterpret_cast<char*>(cfg.sta.password), wifi.password, sizeof(cfg.sta.password) - 1);
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_config(WIFI_IF_STA, &cfg);
  return esp_wifi_start() == ESP_OK ? Err::Ok : Err::Invalid;
}
#endif
}  // namespace detail_esp

inline Err begin(const Wifi& wifi, uint32_t timeout_ms) {
  using namespace detail_esp;
  if (g_started) return Err::Busy;
  g_started = true;
  g_events = xEventGroupCreateStatic(&g_events_mem);
  esp_netif_init();
  esp_event_loop_create_default();   // ESP_ERR_INVALID_STATE when the app made it already: fine
  if (Err e = start_link(wifi); e != Err::Ok) return e;
  if (!(xEventGroupWaitBits(g_events, kGotIp, pdFALSE, pdTRUE, pdMS_TO_TICKS(timeout_ms)) & kGotIp)) {
    log::error("net: no address after %u ms on %s (still trying)", unsigned(timeout_ms), kLink);
    return Err::Timeout;
  }
  log::info("net: up %s on %s", g_ip, kLink);
  return Err::Ok;
}

inline bool up() { return detail_esp::g_up; }
inline const char* ip() { return detail_esp::g_ip; }
inline const char* link() { return detail_esp::kLink; }

inline void on_change(ChangeCallback cb, void* ctx) {
  detail_esp::g_ctx = ctx;
  detail_esp::g_cb = cb;
}

namespace detail_esp {
inline bool g_sntp_started = false;
}

inline Err sync_time(const char* server, uint32_t timeout_ms) {
  if (!detail_esp::g_up) return Err::Invalid;
  if (!detail_esp::g_sntp_started) {
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(server);
    if (esp_netif_sntp_init(&cfg) != ESP_OK) return Err::Invalid;
    detail_esp::g_sntp_started = true;
  }
  if (time_synced()) return Err::Ok;
  if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(timeout_ms)) != ESP_OK) {
    log::warn("net: no SNTP answer from %s after %u ms (still trying)", server, unsigned(timeout_ms));
    return Err::Timeout;
  }
  log::info("net: time %lld from %s", static_cast<long long>(unix_time()), server);
  return Err::Ok;
}

inline bool time_synced() { return detail_esp::g_sntp_started && unix_time() > 0; }

inline int64_t unix_time() {
  if (!detail_esp::g_sntp_started) return 0;
  timeval tv{};
  gettimeofday(&tv, nullptr);
  return tv.tv_sec > 1600000000 ? tv.tv_sec : 0;   // before 2020: not set yet (the clock starts at 1970)
}

}  // namespace verino::net
