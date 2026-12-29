// Verino network (opt-in: #include <verino_net.h>). Apache-2.0.
//
// One call brings the network up (decision D-050, D-051):
//   - ESP32 family on hardware: Wi-Fi station with the given credentials, reconnecting when the access
//     point goes away;
//   - an ESP32, ESP32-C3 or ESP32-S3 build for simulation (CONFIG_ETH_USE_OPENETH, Simora/QEMU): the emulated Ethernet behind
//     QEMU's NAT; the credentials are ignored. QEMU emulates no Wi-Fi radio (Simora docs/network.md);
//   - STM32, nRF52840 and i.MX RT: Ethernet over a WIZnet W5500 on SPI, begin(W5500{spi, cs}). The chip runs TCP/IP itself; Verino
//     adds DHCP, DNS and SNTP clients (backends/stm32_net.ipp). Simora models the W5500 (S2-08);
//   - native: a simulated link the test drives (verino::native::net_link).
// Tcp and Udp below are the same on every target. On ESP32 everything above esp_netif (lwIP sockets,
// esp_http_client, MQTT, OTA) is also there as plain ESP-IDF; on STM32 Tcp and Udp are the whole stack.
// MQTT on every target: verino_mqtt.h (vr::net::Mqtt over Tcp).
// sync_time() sets the clock over SNTP; in Simora the scenario's sntp and dns services answer it.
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
#elif defined(VR_BACKEND_NUMICRO)
#define VR_HAS_NET 0   // not yet
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#define VR_HAS_NET 1
#else
#define VR_HAS_NET 1
#endif
#endif

#if !VR_HAS_NET
#error "vr::net needs Wi-Fi (ESP32 family), a W5500 (STM32, nRF52840, i.MX RT) or the native build"
#endif

// VR_NET_W5500: 1 where the network is a W5500 on SPI and nothing else (STM32, nRF52840, i.MX RT).
// VR_NET_HAS_W5500: 1 where begin(W5500{...}) exists: STM32, and ESP32 when the project has ESP-IDF's W5500
// component (idf_component.yml: espressif/w5500); there the W5500 is an Ethernet MAC under ESP-IDF's own
// network stack (lwIP), so esp-mqtt, esp_http_client, HTTPS and OTA work over it as over Wi-Fi (D-053).
#if defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_MCUX)
#define VR_NET_W5500 1
#else
#define VR_NET_W5500 0
#endif
#if defined(ESP_PLATFORM) && defined(__has_include)
#include "sdkconfig.h"
#if __has_include("esp_eth_mac_w5500.h") && defined(CONFIG_ETH_USE_SPI_ETHERNET)
#define VR_NET_W5500_ESP 1   // the component, and SPI Ethernet on in sdkconfig (the simulator's build turns it off)
#endif
#endif
#ifndef VR_NET_W5500_ESP
#define VR_NET_W5500_ESP 0
#endif
#define VR_NET_HAS_W5500 (VR_NET_W5500 || VR_NET_W5500_ESP)

namespace verino::net {

#if VR_NET_HAS_W5500
// A W5500 on an SPI bus. The MAC address: STM32 a hash of the chip's unique ID (locally administered), ESP32
// the chip's Ethernet MAC from eFuse; the same on every start. The address from DHCP. reset: the RSTn pin,
// pulsed at begin() when given.
struct W5500 {
  Spi& spi;
  PinId cs;
  PinId reset = kNoPin;
  uint32_t hz = mhz(10);
};

// Resets the W5500, waits for the Ethernet link and runs DHCP, all within timeout_ms. Err::Ok when up; Err::Invalid
// when no W5500 answers on the bus (call it again later); Err::Timeout without link or DHCP answer: it goes on trying,
// up() tells when the address is there; Err::Busy when already started. A W5500 that lost its power or its wires is set
// up again when it answers. Logs one line with the address and the link (ethernet (w5500)). STM32: no background task,
// the link is checked whenever a vr::net function runs (call up() in the main loop to get on_change), and
// the DHCP lease is renewed there too. ESP32: ESP-IDF's driver in polling mode (no INTn pin needed) and
// its network task; on_change comes from there.
Err begin(const W5500& eth, uint32_t timeout_ms = 15000);
#endif
#if !VR_NET_W5500
struct Wifi {
  const char* ssid;
  const char* password;
};

// Starts the network and waits up to timeout_ms for an IP address. Err::Ok when up; Err::Timeout when no
// address came in time (the network keeps trying); Err::Invalid without an SSID on Wi-Fi hardware;
// again on Wi-Fi: leaves the network and joins this one (a password typed wrong); Err::Busy when an Ethernet link was started.
// Logs one line with the address and the link (wifi | ethernet (sim)).
Err begin(const Wifi& wifi, uint32_t timeout_ms = 15000);
#endif

bool up();                 // true while the link is connected and an IP address is held
const char* ip();          // "10.0.2.15"; "" while down
const char* link();        // "wifi", "ethernet (sim)", "ethernet (w5500)" or "native (sim)"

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
// every hour; STM32: queries again hourly, when a vr::net function runs after it is due). Err::Ok when the
// time is set; Err::Timeout when no answer came in time (it keeps trying);
// Err::Invalid while the network is down. A second call only waits. time() and localtime use the clock.
Err sync_time(const char* server = "pool.ntp.org", uint32_t timeout_ms = 10000);
bool time_synced();        // true after the first SNTP answer
int64_t unix_time();       // seconds since 1970-01-01 UTC; 0 until synced

// The address of a host name ("10.0.2.15" form, at least 16 bytes); an address in that form passes as it is.
// Err::Ok; Err::Invalid while the network is down or for an unknown name; Err::Timeout without an answer.
Err resolve(const char* host, char* ip, size_t n, uint32_t timeout_ms = 5000);

// A TCP connection (client). Same on every target: BSD sockets on ESP32 (lwIP) and native, a hardware
// socket on the W5500 (8 sockets, shared with Udp and with DHCP/DNS/SNTP while they run).
class Tcp {
 public:
  Tcp() = default;
  ~Tcp() { close(); }
  Tcp(const Tcp&) = delete;
  Tcp& operator=(const Tcp&) = delete;
  // Err::Ok when connected; Err::Timeout when the host did not answer or refused; Err::Invalid while the
  // network is down or for an unknown name; Err::Busy when this one is connected or no socket is free.
  Err connect(const char* host, uint16_t port, uint32_t timeout_ms = 5000);
  // Bytes sent: all of them, or fewer when the connection broke (it is then closed).
  size_t write(const void* data, size_t n);
  size_t write(const char* text);
  // Up to n bytes: what is there, or waits up to timeout_ms for the first byte. 0: nothing yet or closed.
  size_t read(void* buf, size_t n, uint32_t timeout_ms = 0);
  size_t available();
  // True while the connection is open, and after the other side closed it while unread bytes remain.
  bool connected();
  void close();

 private:
  friend class TcpServer;
  int h_ = -1;
};

// A TCP server: listens on a port, hands each incoming connection to a Tcp. Poll accept() from the loop (no
// callback, no task). ESP32 and native: a listening socket (backlog 2); W5500: one hardware socket in LISTEN
// that becomes the connection, after which the next free socket listens.
//   vr::net::TcpServer web;  web.begin(80);
//   vr::net::Tcp c;  if (web.accept(c) == vr::Err::Ok) { ... c.read(...); c.write(...); c.close(); }
class TcpServer {
 public:
  TcpServer() = default;
  ~TcpServer() { close(); }
  TcpServer(const TcpServer&) = delete;
  TcpServer& operator=(const TcpServer&) = delete;
  // Err::Ok when listening; Err::Invalid while the network is down; Err::Busy when already listening or no
  // socket is free.
  Err begin(uint16_t port);
  // A waiting connection into `client`: Err::Ok; Err::Timeout when none came within timeout_ms (0: look once);
  // Err::Busy when client is still open; Err::Invalid when not listening.
  Err accept(Tcp& client, uint32_t timeout_ms = 0);
  void close();

 private:
  int h_ = -1;
  uint16_t port_ = 0;
};

// UDP datagrams. begin() binds the local port (0: any).
class Udp {
 public:
  Udp() = default;
  ~Udp() { close(); }
  Udp(const Udp&) = delete;
  Udp& operator=(const Udp&) = delete;
  Err begin(uint16_t local_port = 0);
  Err send(const char* host, uint16_t port, const void* data, size_t n);
  // The next datagram, cut to n bytes; waits up to timeout_ms for one. from_ip (16 bytes) and from_port get
  // the sender when given. 0 when none came.
  size_t receive(void* buf, size_t n, uint32_t timeout_ms = 0, char* from_ip = nullptr,
                 uint16_t* from_port = nullptr);
  void close();

 private:
  int h_ = -1;
};

}  // namespace verino::net

#if defined(ESP_PLATFORM)
#include "backends/espidf_net.ipp"
#include "backends/bsd_sockets.ipp"
#elif VR_NET_W5500
#include "backends/stm32_net.ipp"
#else
#include "backends/bsd_sockets.ipp"
#endif
