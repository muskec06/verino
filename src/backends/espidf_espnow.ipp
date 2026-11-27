// vr::espnow on ESP-IDF (decision D-054), included by verino_espnow.h only. Apache-2.0.
// Hardware: esp_now over the Wi-Fi radio. Simulation build (CONFIG_ETH_USE_OPENETH): UDP to Simora's espnow
// service over QEMU's Ethernet, datagram format in simora/services/espnow.py ("H" hello, "S" send, "A" ack,
// "D" data). Header-only like vr::net, so programs without ESP-NOW carry none of it.
#pragma once
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "verino_net.h"

#if defined(CONFIG_ETH_USE_OPENETH)
#include "lwip/sockets.h"
#else
#include "esp_now.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#endif

namespace verino::espnow {
namespace detail_esp {
inline bool g_started = false;
inline Handler g_handler = nullptr;
inline StaticEventGroup_t g_events_mem;
inline EventGroupHandle_t g_events = nullptr;
constexpr EventBits_t kSentOk = 1, kSentFail = 2;

inline Mac own_mac() {
  Mac m;
  esp_read_mac(m.b, ESP_MAC_WIFI_STA);
  return m;
}

#if defined(CONFIG_ETH_USE_OPENETH)
// --- simulation: UDP to 10.0.2.100:7700 ---
constexpr uint16_t kPort = 7700;
inline int g_sock = -1;
inline Mac g_waiting{};   // unicast in flight: the address whose ack we wait for

inline void put_server(sockaddr_in* sa) {
  memset(sa, 0, sizeof(*sa));
  sa->sin_family = AF_INET;
  sa->sin_port = htons(kPort);
  inet_pton(AF_INET, "10.0.2.100", &sa->sin_addr);
}

inline void receive_task(void*) {
  uint8_t buf[1 + 6 + kMaxData];
  for (;;) {
    const int n = recv(g_sock, buf, sizeof(buf), 0);
    if (n >= 7 && buf[0] == 'A') {
      Mac m;
      memcpy(m.b, buf + 1, 6);
      if (m == g_waiting) xEventGroupSetBits(g_events, kSentOk);
    } else if (n >= 7 && buf[0] == 'D' && g_handler) {
      Mac from;
      memcpy(from.b, buf + 1, 6);
      g_handler(from, buf + 7, size_t(n - 7));
    } else if (n < 0) {
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
}

inline Err start(uint8_t) {
  if (!net::up() && net::begin({"", ""}) != Err::Ok) return Err::Invalid;   // the simulator's Ethernet
  g_sock = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in local{};
  local.sin_family = AF_INET;
  local.sin_port = htons(kPort);
  if (g_sock < 0 || bind(g_sock, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) return Err::Invalid;
  static StackType_t stack[3072];
  static StaticTask_t tcb;
  xTaskCreateStatic(receive_task, "vr_espnow", sizeof(stack) / sizeof(stack[0]), nullptr, 5, stack, &tcb);
  uint8_t hello[7] = {'H'};
  const Mac me = own_mac();
  memcpy(hello + 1, me.b, 6);
  sockaddr_in sa;
  put_server(&sa);
  sendto(g_sock, hello, sizeof(hello), 0, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
  log::info("espnow: started (simulated over Ethernet, Simora)");
  return Err::Ok;
}

inline Err transmit(const Mac& to, const void* data, size_t n, uint32_t timeout_ms) {
  uint8_t pkt[13 + kMaxData];
  pkt[0] = 'S';
  memcpy(pkt + 1, to.b, 6);
  const Mac me = own_mac();
  memcpy(pkt + 7, me.b, 6);
  memcpy(pkt + 13, data, n);
  g_waiting = to;
  xEventGroupClearBits(g_events, kSentOk | kSentFail);
  sockaddr_in sa;
  put_server(&sa);
  if (sendto(g_sock, pkt, 13 + n, 0, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) < 0) return Err::Invalid;
  if (to == kBroadcast) return Err::Ok;
  return (xEventGroupWaitBits(g_events, kSentOk, pdTRUE, pdFALSE, pdMS_TO_TICKS(timeout_ms)) & kSentOk) ? Err::Ok
                                                                                                         : Err::Timeout;
}

#else
// --- hardware: esp_now ---
inline void on_sent(const esp_now_send_info_t*, esp_now_send_status_t status) {
  xEventGroupSetBits(g_events, status == ESP_NOW_SEND_SUCCESS ? kSentOk : kSentFail);
}
inline void on_recv(const esp_now_recv_info_t* info, const uint8_t* data, int n) {
  if (!g_handler || !info || n < 0) return;
  Mac from;
  memcpy(from.b, info->src_addr, 6);
  g_handler(from, data, size_t(n));
}
inline bool add_peer(const Mac& m) {
  if (esp_now_is_peer_exist(m.b)) return true;
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, m.b, 6);
  p.channel = 0;   // the current channel
  p.ifidx = WIFI_IF_STA;
  return esp_now_add_peer(&p) == ESP_OK;
}
inline Err start(uint8_t channel) {
  const bool wifi_up = net::detail_esp::g_started;   // vr::net brought Wi-Fi up: use it as it is
  if (!wifi_up) {
    esp_err_t e = nvs_flash_init();   // the Wi-Fi driver keeps calibration data in NVS
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      nvs_flash_erase();
      nvs_flash_init();
    }
    esp_netif_init();
    esp_event_loop_create_default();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init) != ESP_OK) return Err::Invalid;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    if (esp_wifi_start() != ESP_OK) return Err::Invalid;
    esp_wifi_set_channel(channel ? channel : 1, WIFI_SECOND_CHAN_NONE);
  } else if (channel) {
    log::warn("espnow: channel %u ignored: Wi-Fi is up, ESP-NOW uses the access point's channel", unsigned(channel));
  }
  if (esp_now_init() != ESP_OK) return Err::Invalid;
  esp_now_register_send_cb(on_sent);
  esp_now_register_recv_cb(on_recv);
  add_peer(kBroadcast);
  char t[18];
  text(own_mac(), t);
  log::info("espnow: started as %s", t);
  return Err::Ok;
}
inline Err transmit(const Mac& to, const void* data, size_t n, uint32_t timeout_ms) {
  if (!add_peer(to)) return Err::Invalid;
  xEventGroupClearBits(g_events, kSentOk | kSentFail);
  if (esp_now_send(to.b, static_cast<const uint8_t*>(data), n) != ESP_OK) return Err::Invalid;
  const EventBits_t b = xEventGroupWaitBits(g_events, kSentOk | kSentFail, pdTRUE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
  if (to == kBroadcast) return Err::Ok;   // a broadcast has no acknowledgement
  return (b & kSentOk) ? Err::Ok : Err::Timeout;
}
#endif
}  // namespace detail_esp

inline Err begin(uint8_t channel) {
  if (detail_esp::g_started) return Err::Busy;
  detail_esp::g_events = xEventGroupCreateStatic(&detail_esp::g_events_mem);
  if (Err e = detail_esp::start(channel); e != Err::Ok) {
    log::error("espnow: could not start");
    return e;
  }
  detail_esp::g_started = true;
  return Err::Ok;
}
inline Err send(const Mac& to, const void* data, size_t n, uint32_t timeout_ms) {
  if (!detail_esp::g_started || n > kMaxData) return Err::Invalid;
  return detail_esp::transmit(to, data, n, timeout_ms);
}
inline void on_receive(Handler h) { detail_esp::g_handler = h; }
inline Mac mac() { return detail_esp::own_mac(); }

}  // namespace verino::espnow
