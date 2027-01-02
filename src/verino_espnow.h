// Verino ESP-NOW (opt-in: #include <verino_espnow.h>). Apache-2.0.
//
// Short packets (up to 250 bytes) between ESP32s by MAC address, no access point (decision D-054):
//   - ESP32 hardware: ESP-IDF's esp_now. begin() starts Wi-Fi in station mode without connecting, or uses the
//     Wi-Fi vr::net::begin() brought up (then the channel is the access point's);
//   - an ESP32, ESP32-C3 or ESP32-S3 build for simulation (CONFIG_ETH_USE_OPENETH): QEMU has no radio, so the packets go as UDP over
//     the emulated Ethernet to Simora's espnow service (10.0.2.100:7700), which plays the other devices;
//     the application code is the same;
//   - native: packets recorded and injected by the test (verino::native::espnow_*).
//
//   vr::espnow::begin();
//   vr::espnow::on_receive([](const vr::espnow::Mac& from, const uint8_t* data, size_t n) { ... });
//   vr::espnow::send(vr::espnow::kBroadcast, "hello", 5);
//
// on_receive runs in the network task (ESP-IDF's Wi-Fi task, or Verino's receive task in the simulator):
// keep it short, hand work to the main loop. Not here: encryption (LMK), long-range mode, ESP-NOW v2's 1470
// bytes; ESP-IDF's API is there for them (esp_now_* after begin()).
#pragma once
#include <cstring>

#include "verino.h"

namespace verino::espnow {

struct Mac {
  uint8_t b[6];
  bool operator==(const Mac& o) const { return memcmp(b, o.b, 6) == 0; }
  bool operator!=(const Mac& o) const { return !(*this == o); }
};
inline constexpr Mac kBroadcast{{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}};
constexpr size_t kMaxData = 250;

using Handler = void (*)(const Mac& from, const uint8_t* data, size_t n);

// Starts ESP-NOW. channel 0: the current Wi-Fi channel (after vr::net::begin) or 1. Err::Ok; Err::Busy when
// started already; Err::Invalid when the radio (or, in the simulator, the network) does not start.
Err begin(uint8_t channel = 0);
// Broadcast: Err::Ok once sent. Unicast: Err::Ok after the peer's acknowledgement, Err::Timeout without one
// within timeout_ms (out of range or off). Err::Invalid when not started or more than kMaxData bytes.
Err send(const Mac& to, const void* data, size_t n, uint32_t timeout_ms = 100);
inline Err send(const Mac& to, const char* text) { return send(to, text, strlen(text)); }
void on_receive(Handler h);
Mac mac();   // this device's address (the Wi-Fi station MAC)

// "aa:bb:cc:dd:ee:ff" <-> Mac
inline bool parse(const char* text, Mac* out) {
  for (int i = 0; i < 6; ++i) {
    unsigned v = 0;
    for (int k = 0; k < 2; ++k, ++text) {
      const char c = *text;
      const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (d < 0) return false;
      v = v * 16 + unsigned(d);
    }
    out->b[i] = uint8_t(v);
    if (i < 5 && *text++ != ':') return false;
  }
  return *text == 0;
}
inline void text(const Mac& m, char out[18]) {
  static const char* hex = "0123456789abcdef";
  for (int i = 0; i < 6; ++i) {
    out[i * 3] = hex[m.b[i] >> 4];
    out[i * 3 + 1] = hex[m.b[i] & 15];
    out[i * 3 + 2] = i < 5 ? ':' : 0;
  }
}

}  // namespace verino::espnow

#if defined(ESP_PLATFORM)
#include "backends/espidf_espnow.ipp"
#elif !defined(USE_HAL_DRIVER) && !defined(VR_BACKEND_MCUX) && !defined(VR_BACKEND_NRF52) && !defined(VR_BACKEND_NUMICRO) && !defined(VR_BACKEND_SAMD21) && !defined(VR_MODE_IOC)
// native: test hooks
namespace verino::native {
struct EspNowPacket {
  espnow::Mac to;
  uint8_t data[espnow::kMaxData];
  size_t n;
};
}  // namespace verino::native
namespace verino::espnow::detail_native {
inline bool g_started = false;
inline Handler g_handler = nullptr;
inline Mac g_mac{{0x02, 0x00, 0x00, 0x00, 0x00, 0x01}};
inline native::EspNowPacket g_sent[16];
inline size_t g_nsent = 0;
inline Mac g_peers[8];
inline size_t g_npeers = 0;
}  // namespace verino::espnow::detail_native
namespace verino::espnow {
inline Err begin(uint8_t) {
  if (detail_native::g_started) return Err::Busy;
  detail_native::g_started = true;
  return Err::Ok;
}
inline Err send(const Mac& to, const void* data, size_t n, uint32_t) {
  using namespace detail_native;
  if (!g_started || n > kMaxData) return Err::Invalid;
  native::EspNowPacket& p = g_sent[g_nsent % 16];
  p.to = to;
  memcpy(p.data, data, n);
  p.n = n;
  ++g_nsent;
  if (to == kBroadcast) return Err::Ok;
  for (size_t i = 0; i < g_npeers; ++i) {
    if (g_peers[i] == to) return Err::Ok;
  }
  return Err::Timeout;
}
inline void on_receive(Handler h) { detail_native::g_handler = h; }
inline Mac mac() { return detail_native::g_mac; }
}  // namespace verino::espnow
namespace verino::native {
// Test hooks: devices in range (unicast to them is acknowledged), a packet from one of them, what was sent.
inline void espnow_reset() {
  espnow::detail_native::g_started = false;
  espnow::detail_native::g_handler = nullptr;
  espnow::detail_native::g_nsent = espnow::detail_native::g_npeers = 0;
}
inline void espnow_peer(const espnow::Mac& m) {
  if (espnow::detail_native::g_npeers < 8) espnow::detail_native::g_peers[espnow::detail_native::g_npeers++] = m;
}
inline void espnow_receive(const espnow::Mac& from, const void* data, size_t n) {
  if (espnow::detail_native::g_started && espnow::detail_native::g_handler)
    espnow::detail_native::g_handler(from, static_cast<const uint8_t*>(data), n);
}
inline size_t espnow_sent_count() { return espnow::detail_native::g_nsent; }
inline const EspNowPacket& espnow_sent(size_t i) { return espnow::detail_native::g_sent[i % 16]; }
}  // namespace verino::native
#else
#error "vr::espnow needs an ESP32 (or the native build for tests)"
#endif
