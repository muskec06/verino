// vr::net on ESP-IDF, included by verino_net.h only (D-050): Wi-Fi station on hardware, the emulated
// OpenCores Ethernet in a simulation build (CONFIG_ETH_USE_OPENETH, Simora/QEMU).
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
#if defined(CONFIG_ETH_USE_OPENETH) || VR_NET_W5500_ESP
#include "esp_eth.h"
#endif
#if VR_NET_W5500_ESP
#include "esp_mac.h"
#include "esp_eth_mac_w5500.h"
#include "esp_eth_phy_w5500.h"
#include "esp_timer.h"
#endif
#if !defined(CONFIG_ETH_USE_OPENETH)
#include "esp_wifi.h"
#include "nvs_flash.h"
#endif

namespace verino::net {
namespace detail_esp {
inline std::atomic<bool> g_up{false};
inline bool g_started = false;
inline char g_ip[16] = "";
inline ChangeCallback g_cb = nullptr;
inline const char* g_link = nullptr;   // set by begin(): Wi-Fi / the simulator's Ethernet, or the W5500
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
  if (!g_up) log::info("net: up %s on %s", g_ip, g_link);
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

#if defined(CONFIG_ETH_USE_OPENETH) || VR_NET_W5500_ESP
// An installed Ethernet driver under esp_netif: the same events as for the simulator's MAC.
inline Err start_eth(esp_netif_t* netif, esp_eth_handle_t h) {
  esp_netif_attach(netif, esp_eth_new_netif_glue(h));
  esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_got_ip, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, on_lost_ip, nullptr);
  esp_event_handler_register(ETH_EVENT, ETHERNET_EVENT_DISCONNECTED,
                             [](void*, esp_event_base_t, int32_t, void*) { on_link_down(); }, nullptr);
  return esp_eth_start(h) == ESP_OK ? Err::Ok : Err::Invalid;
}
#endif

#if VR_NET_W5500_ESP
// ESP-IDF's W5500 driver (component espressif/w5500): the chip as an Ethernet MAC (MACRAW), polled every
// 10 ms so no INTn pin is needed. The SPI bus is the one vr::Spi set up; the driver adds its own device.
//
// The driver sets the chip up once. One that lost its power (its cable) has lost its settings: twice a second one of them is
// read back, and a chip that answers again is set up and started like the first time; DHCP and "got IP" follow.
inline esp_eth_handle_t g_w5500 = nullptr;
inline esp_eth_mac_t* g_w5500_mac = nullptr;
inline bool g_w5500_lost = false;

inline uint8_t w5500_reg(uint32_t offset, uint32_t block) {   // the driver's own address form: offset, then the block-select bits
  uint32_t v = 0;
  return g_w5500_mac->read_phy_reg(g_w5500_mac, 0, offset << 16 | block << 3, &v) == ESP_OK ? uint8_t(v) : 0xFF;
}

inline void watch_w5500(void*) {
  constexpr uint8_t kRxKb = 16;   // Sn_RXBUF_SIZE of socket 0 as the driver sets it, 2 after a reset, FFh with nobody on the bus
  if (!g_w5500_lost) {
    if (w5500_reg(0x001E, 1) == kRxKb || w5500_reg(0x001E, 1) == kRxKb) return;   // twice: one disturbed read is no loss
    g_w5500_lost = true;
    log::error("net: the W5500 does not answer or lost its power");
    on_link_down();
  }
  if (w5500_reg(0x0039, 0) != 0x04) return;   // VERSIONR
  uint8_t addr[6];
  esp_eth_ioctl(g_w5500, ETH_CMD_G_MAC_ADDR, addr);
  esp_eth_stop(g_w5500);
  if (g_w5500_mac->init(g_w5500_mac) != ESP_OK) return;
  esp_eth_ioctl(g_w5500, ETH_CMD_S_MAC_ADDR, addr);
  if (esp_eth_start(g_w5500) == ESP_OK) g_w5500_lost = false;
}

inline Err start_w5500(const W5500& eth) {
  esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
  esp_netif_t* netif = esp_netif_new(&cfg);
  spi_device_interface_config_t dev = {};
  dev.mode = 0;
  dev.clock_speed_hz = int(eth.hz);
  dev.queue_size = 20;
  dev.spics_io_num = int(eth.cs);
  eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(spi_host_device_t(eth.spi.bus().port - 1), &dev);
  w5500.base.int_gpio_num = -1;
  w5500.base.poll_period_ms = 10;
  eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
  eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
  phy_cfg.reset_gpio_num = eth.reset == kNoPin ? -1 : int(eth.reset);
  esp_eth_mac_t* mac = esp_eth_mac_new_w5500(&w5500, &mac_cfg);
  esp_eth_phy_t* phy = esp_eth_phy_new_w5500(&phy_cfg);
  esp_eth_handle_t h = nullptr;
  esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
  if (!mac || !phy || esp_eth_driver_install(&eth_cfg, &h) != ESP_OK) {
    log::error("net: no W5500 on SPI%u (CS GPIO%u)", unsigned(eth.spi.bus().port), unsigned(eth.cs));
    if (phy) phy->del(phy);
    if (mac) mac->del(mac);
    esp_netif_destroy(netif);
    g_started = false;   // begin() can be called again
    return Err::Invalid;
  }
  uint8_t addr[6];   // the W5500 has no MAC of its own
  esp_read_mac(addr, ESP_MAC_ETH);
  esp_eth_ioctl(h, ETH_CMD_S_MAC_ADDR, addr);
  if (Err e = start_eth(netif, h); e != Err::Ok) return e;
  g_w5500 = h, g_w5500_mac = mac;
  esp_timer_create_args_t watch = {};
  watch.callback = watch_w5500;
  watch.name = "w5500";
  watch.skip_unhandled_events = true;
  esp_timer_handle_t timer = nullptr;
  if (esp_timer_create(&watch, &timer) == ESP_OK) esp_timer_start_periodic(timer, 500000);
  return Err::Ok;
}
#endif

#if defined(CONFIG_ETH_USE_OPENETH)
constexpr const char* kLinkName = "ethernet (sim)";

inline Err start_link(const Wifi&) {
  esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
  esp_netif_t* netif = esp_netif_new(&cfg);
  eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
  eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
  phy_cfg.autonego_timeout_ms = 100;
  phy_cfg.reset_gpio_num = -1;   // the default is GPIO5: the application's pin (SCL on an ESP32-C3) would become the PHY's reset
  esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_cfg), esp_eth_phy_new_generic(&phy_cfg));
  esp_eth_handle_t h = nullptr;
  if (esp_eth_driver_install(&eth_cfg, &h) != ESP_OK) {
    log::error("net: Ethernet driver failed (is this the QEMU build with -nic user,model=open_eth?)");
    return Err::Invalid;
  }
  return start_eth(netif, h);
}
#else
constexpr const char* kLinkName = "wifi";

// Says once why the access point is not joined; again when the reason changes or after a link that worked.
inline void say_reason(uint8_t reason) {
  static uint8_t said;
  if (g_up) said = 0;
  if (reason == said) return;
  said = reason;
  const char* why = "the link was lost";
  switch (reason) {
    case WIFI_REASON_NO_AP_FOUND: why = "no access point with this name"; break;
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: why = "the access point's security does not match"; break;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: why = "refused, is the password right?"; break;
    case WIFI_REASON_BEACON_TIMEOUT: why = "the access point is gone"; break;
    default: break;
  }
  log::warn("net: Wi-Fi: %s (reason %u), trying again", why, unsigned(reason));
}

inline std::atomic<bool> g_hold{false};   // join() changes the network: no attempts with the old one

inline void on_wifi(void*, esp_event_base_t, int32_t id, void* data) {
  if (g_hold) return;
  if (id == WIFI_EVENT_STA_DISCONNECTED) {
    say_reason(static_cast<wifi_event_sta_disconnected_t*>(data)->reason);
    on_link_down();
  }
  if (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED) esp_wifi_connect();   // keeps retrying
}

inline wifi_config_t station(const Wifi& wifi) {
  wifi_config_t cfg = {};
  strncpy(reinterpret_cast<char*>(cfg.sta.ssid), wifi.ssid, sizeof(cfg.sta.ssid) - 1);
  if (wifi.password) strncpy(reinterpret_cast<char*>(cfg.sta.password), wifi.password, sizeof(cfg.sta.password) - 1);
  return cfg;
}

// begin() again, with another name or password (typed wrong, or the device moved): leaves the old network and joins this one.
inline Err join(const Wifi& wifi) {
  if (!wifi.ssid || !wifi.ssid[0]) return Err::Invalid;
  wifi_config_t cfg = station(wifi);
  g_hold = true;
  on_link_down();
  esp_err_t e = ESP_FAIL;
  for (int i = 0; i < 150 && e != ESP_OK; ++i) {   // refused while an attempt runs, up to 3 s
    esp_wifi_disconnect();
    e = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (e != ESP_OK) delay_ms(20);
  }
  delay_ms(20);   // the last "disconnected" event has passed
  g_hold = false;
  esp_wifi_connect();
  return e == ESP_OK ? Err::Ok : Err::Invalid;
}

Err start_link(const Wifi& wifi) {
  if (!wifi.ssid || !wifi.ssid[0]) {
    log::error("net: no Wi-Fi SSID (pass it from the environment at build time)");
    g_started = false;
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
  wifi_config_t cfg = station(wifi);
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_config(WIFI_IF_STA, &cfg);
  return esp_wifi_start() == ESP_OK ? Err::Ok : Err::Invalid;
}
#endif
}  // namespace detail_esp

namespace detail_esp {
inline Err wait_ip(uint32_t timeout_ms) {
  if (xEventGroupWaitBits(g_events, kGotIp, pdFALSE, pdTRUE, pdMS_TO_TICKS(timeout_ms)) & kGotIp) return Err::Ok;
  log::error("net: no address after %u ms on %s (still trying)", unsigned(timeout_ms), g_link);
  return Err::Timeout;
}

// Shared by both begin()s: start the link, then wait for DHCP.
template <typename Start>
inline Err begin_with(const char* link, uint32_t timeout_ms, Start start) {
  if (g_started) return Err::Busy;
  g_started = true;
  g_link = link;
  g_events = xEventGroupCreateStatic(&g_events_mem);
  esp_netif_init();
  esp_event_loop_create_default();   // ESP_ERR_INVALID_STATE when the app made it already: fine
  if (Err e = start(); e != Err::Ok) return e;
  return wait_ip(timeout_ms);
}
}  // namespace detail_esp

inline Err begin(const Wifi& wifi, uint32_t timeout_ms) {
  if (detail_esp::g_started && detail_esp::g_link == detail_esp::kLinkName) {
#ifndef CONFIG_ETH_USE_OPENETH   // the simulator's Ethernet has no name or password: only wait
    if (Err e = detail_esp::join(wifi); e != Err::Ok) return e;
#endif
    return detail_esp::wait_ip(timeout_ms);
  }
  return detail_esp::begin_with(detail_esp::kLinkName, timeout_ms, [&] { return detail_esp::start_link(wifi); });
}
#if VR_NET_W5500_ESP
inline Err begin(const W5500& eth, uint32_t timeout_ms) {
  return detail_esp::begin_with("ethernet (w5500)", timeout_ms, [&] { return detail_esp::start_w5500(eth); });
}
#endif

inline bool up() { return detail_esp::g_up; }
inline const char* ip() { return detail_esp::g_ip; }
inline const char* link() { return detail_esp::g_link ? detail_esp::g_link : detail_esp::kLinkName; }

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
