// Verino network (opt-in: #include <verino_net.h>). Apache-2.0.
//
// One call brings the network up; everything above it (lwIP sockets, esp_http_client, MQTT, OTA) is the
// plain ESP-IDF API and stays the same on every target (decision D-050):
//   - ESP32 family on hardware: Wi-Fi station with the given credentials, reconnecting when the access
//     point goes away;
//   - an ESP32 build for simulation (CONFIG_ETH_USE_OPENETH, Tezgah/QEMU): the emulated Ethernet behind
//     QEMU's NAT; the credentials are ignored. QEMU emulates no Wi-Fi radio (Tezgah docs/network.md);
//   - native: a simulated link the test drives (verino::native::net_link).
// sync_time() sets the clock over SNTP; in Tezgah the scenario's sntp and dns services answer it.
// Keep credentials out of the code and the repository: pass them from the environment at build time
// (examples/net_http/platformio.ini).
#pragma once
#include "verino.h"

#ifndef VR_HAS_NET
#if defined(ESP_PLATFORM)
#include "soc/soc_caps.h"
#if (defined(SOC_WIFI_SUPPORTED) && SOC_WIFI_SUPPORTED) || defined(CONFIG_ETH_USE_OPENETH)
#define VR_HAS_NET 1
#else
#define VR_HAS_NET 0
#endif
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#define VR_HAS_NET 0
#else
#define VR_HAS_NET 1
#endif
#endif

#if !VR_HAS_NET
#error "vr::net needs a chip with Wi-Fi (ESP32 family) or the native build; STM32 has no network in Verino yet"
#endif

namespace verino::net {

struct Wifi {
  const char* ssid;
  const char* password;
};

// Starts the network and waits up to timeout_ms for an IP address. Err::Ok when up; Err::Timeout when no
// address came in time (the network keeps trying); Err::Invalid without an SSID on Wi-Fi hardware;
// Err::Busy when already started. Logs one line with the address and the link (wifi | ethernet (sim)).
Err begin(const Wifi& wifi, uint32_t timeout_ms = 15000);

bool up();                 // true while the link is connected and an IP address is held
const char* ip();          // "10.0.2.15"; "" while down
const char* link();        // "wifi", "ethernet (sim)" or "native (sim)"

// Called on every change of up(): after an IP arrives, and at once when the link drops (access point gone,
// cable out), not only when ESP-IDF's 120 s "IP lost" timer runs out.
// Runs in the network event task: keep it short, set a flag. One callback; a later call replaces it.
using ChangeCallback = void (*)(bool up, void* ctx);
void on_change(ChangeCallback cb, void* ctx = nullptr);
inline void on_change(void (*cb)(bool up)) {
  on_change(cb ? [](bool u, void* f) { reinterpret_cast<void (*)(bool)>(f)(u); } : ChangeCallback{nullptr},
            reinterpret_cast<void*>(cb));
}

// Wall-clock time over SNTP (once the network is up). sync_time() starts SNTP with that server (a name or
// an address) and waits up to timeout_ms for the first answer; SNTP then keeps the clock in step (ESP-IDF:
// every hour). Err::Ok when the time is set; Err::Timeout when no answer came in time (it keeps trying);
// Err::Invalid while the network is down. A second call only waits. time() and localtime use the clock.
Err sync_time(const char* server = "pool.ntp.org", uint32_t timeout_ms = 10000);
bool time_synced();        // true after the first SNTP answer
int64_t unix_time();       // seconds since 1970-01-01 UTC; 0 until synced

}  // namespace verino::net

#if defined(ESP_PLATFORM)
#include "backends/espidf_net.ipp"
#endif
