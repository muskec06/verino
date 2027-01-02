// Verino BLE (opt-in: #include <verino_ble.h>). Apache-2.0.
//
// A BLE peripheral in one call, like vr::net for Wi-Fi (decision D-055): advertise a name and offer a serial
// line over BLE, the Nordic UART Service that phone apps (nRF Connect, Serial Bluetooth Terminal, Web
// Bluetooth pages) know:
//   - ESP32 hardware: ESP-IDF's NimBLE host on the chip's controller;
//   - an ESP32, ESP32-C3 or ESP32-S3 build for simulation (CONFIG_BT_CONTROLLER_DISABLED + NimBLE's UART transport): the same host
//     talks HCI over UART1 to Simora's controller model, which also plays the phone (QEMU has no radio);
//   - native: a simulated central the test drives (verino::native::ble_*).
//
//   vr::ble::begin("verino-demo");
//   vr::ble::print("hello\n");                 // notify the phone (when it subscribed)
//   char buf[32]; size_t n = vr::ble::read(buf, sizeof(buf));   // what the phone wrote
//
// One connection at a time; advertising starts again after a disconnect. Not here yet: pairing and
// encryption, more services and characteristics (use NimBLE's API next to this one), the central role,
// Classic Bluetooth (SPP, audio).
#pragma once
#include <atomic>
#include <cstring>

#include "verino.h"

namespace verino::ble {

using ChangeCallback = void (*)(bool connected);

// NimBLE up, GATT server with the UART service, advertising `name`. Err::Ok; Err::Busy when started;
// Err::Invalid when the controller does not start (simulator: the scenario has no ble service).
Err begin(const char* name);
bool connected();
// Sends to the phone as notifications of the TX characteristic, in pieces of (MTU - 3) bytes. Returns the
// bytes sent: 0 when nobody is connected or notifications are off.
size_t write(const void* data, size_t n);
inline size_t print(const char* text) { return write(text, strlen(text)); }
// What the phone wrote to the RX characteristic: up to n bytes from a 512-byte buffer (older bytes are
// dropped when it overflows). 0 when there is nothing.
size_t read(void* buf, size_t n);
size_t available();
void on_change(ChangeCallback cb);   // connect / disconnect, from the BLE task: keep it short

// Nordic UART Service UUIDs (little-endian bytes as NimBLE wants them are in the backend).
inline constexpr const char* kUartService = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
inline constexpr const char* kUartRx = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";   // phone -> device (write)
inline constexpr const char* kUartTx = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";   // device -> phone (notify)

namespace detail {
// The RX buffer, shared by the backends: one writer (the BLE task), one reader (the app).
struct Ring {
  uint8_t buf[512];
  std::atomic<size_t> head{0}, tail{0};
  void put(const uint8_t* d, size_t n) {
    size_t h = head.load();
    for (size_t i = 0; i < n; ++i) buf[h++ % sizeof(buf)] = d[i];
    head.store(h);
    size_t t = tail.load();
    while (h - t > sizeof(buf) && !tail.compare_exchange_weak(t, h - sizeof(buf))) {
    }
  }
  size_t size() const { return head.load() - tail.load(); }
  size_t get(uint8_t* d, size_t n) {
    size_t t = tail.load(), k = 0;
    const size_t h = head.load();
    while (k < n && t != h) d[k++] = buf[t++ % sizeof(buf)];
    tail.store(t);
    return k;
  }
  void clear() {
    head.store(0);
    tail.store(0);
  }
};
}  // namespace detail

}  // namespace verino::ble

#if defined(ESP_PLATFORM)
#include "backends/espidf_ble.ipp"
#elif !defined(USE_HAL_DRIVER) && !defined(VR_BACKEND_MCUX) && !defined(VR_BACKEND_NRF52) && !defined(VR_BACKEND_NUMICRO) && !defined(VR_BACKEND_SAMD21) && !defined(VR_MODE_IOC)
namespace verino::ble::detail_native {
inline bool g_started = false, g_connected = false, g_subscribed = false;
inline char g_name[32] = "";
inline detail::Ring g_rx;
inline uint8_t g_tx[1024];
inline size_t g_ntx = 0;
inline uint16_t g_mtu = 23;
inline ChangeCallback g_cb = nullptr;
}  // namespace verino::ble::detail_native
namespace verino::ble {
inline Err begin(const char* name) {
  using namespace detail_native;
  if (g_started) return Err::Busy;
  if (!name) return Err::Invalid;
  g_started = true;
  strncpy(g_name, name, sizeof(g_name) - 1);
  return Err::Ok;
}
inline bool connected() { return detail_native::g_connected; }
inline size_t write(const void* data, size_t n) {
  using namespace detail_native;
  if (!g_connected || !g_subscribed) return 0;
  const size_t k = n < sizeof(g_tx) - g_ntx ? n : sizeof(g_tx) - g_ntx;
  memcpy(g_tx + g_ntx, data, k);
  g_ntx += k;
  return k;
}
inline size_t read(void* buf, size_t n) { return detail_native::g_rx.get(static_cast<uint8_t*>(buf), n); }
inline size_t available() { return detail_native::g_rx.size(); }
inline void on_change(ChangeCallback cb) { detail_native::g_cb = cb; }
}  // namespace verino::ble
namespace verino::native {
// Test hooks: a phone connects (and subscribes), writes, reads what the device notified.
inline void ble_reset() {
  using namespace ble::detail_native;
  g_started = g_connected = g_subscribed = false;
  g_name[0] = 0;
  g_rx.clear();
  g_ntx = 0;
  g_cb = nullptr;
}
inline const char* ble_advertised_name() { return ble::detail_native::g_started ? ble::detail_native::g_name : ""; }
inline void ble_connect(bool subscribe = true) {
  using namespace ble::detail_native;
  if (!g_started || g_connected) return;
  g_connected = true;
  g_subscribed = subscribe;
  if (g_cb) g_cb(true);
}
inline void ble_disconnect() {
  using namespace ble::detail_native;
  if (!g_connected) return;
  g_connected = g_subscribed = false;
  if (g_cb) g_cb(false);
}
inline void ble_write(const void* data, size_t n) {
  if (ble::detail_native::g_connected) ble::detail_native::g_rx.put(static_cast<const uint8_t*>(data), n);
}
inline size_t ble_notified(char* out, size_t n) {   // what the device sent since the last call
  using namespace ble::detail_native;
  const size_t k = g_ntx < n ? g_ntx : n;
  memcpy(out, g_tx, k);
  memmove(g_tx, g_tx + k, g_ntx - k);
  g_ntx -= k;
  return k;
}
}  // namespace verino::native
#else
#error "vr::ble needs an ESP32 (or the native build for tests)"
#endif
