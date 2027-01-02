// Network example: bring the network up with one call, then an HTTP GET over vr::net::Tcp every 5 s.
// The same code on ESP32 (Wi-Fi on hardware, the emulated Ethernet in the simulator) and on STM32 with a
// W5500 Ethernet module on SPI1; only the begin() line differs.
#include <verino.h>
#include <verino_net.h>

#include <cstring>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif
#ifndef NET_HOST
#define NET_HOST "10.0.2.100"
#endif
#ifndef NET_PORT
#define NET_PORT 80
#endif
#ifndef NET_PATH
#define NET_PATH "/hello"
#endif

namespace {
volatile bool g_changed = false;

#if defined(VR_BACKEND_NUMICRO)
// NuMaker-M032SE, Arduino header: SCK D13 (PA2), MISO D12 (PA1), MOSI D11 (PA0), CS D10 (PA3).
vr::Spi spi{{0, 2, 0, 1}};
constexpr vr::PinId kEthCs = 3;
#elif defined(VR_BACKEND_SAMD21)
// Arduino Zero, ICSP connector: SCK PB11, MISO PA12, MOSI PB10; CS D10 (PA18).
vr::Spi spi{{4, 43, 42, 12}};
constexpr vr::PinId kEthCs = 18;
#elif VR_NET_W5500
// W5500 module: SCK PA5, MISO PA6, MOSI PA7, CS PA4 (BlackPill). No reset pin wired.
vr::Spi spi{{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6}};
constexpr vr::PinId kEthCs = 0 * 16 + 4;
#endif

// GET NET_PATH; logs "NET http <status> <first body line>".
void get() {
  vr::net::Tcp tcp;
  if (tcp.connect(NET_HOST, NET_PORT, 3000) != vr::Err::Ok) {
    vr::log::error("NET http %s:%d: cannot connect", NET_HOST, NET_PORT);
    return;
  }
  char req[128];
  vr::format(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", NET_PATH, NET_HOST);
  tcp.write(req);
  static char reply[512];
  size_t n = 0;
  const uint32_t t0 = vr::millis();
  while (n < sizeof(reply) - 1 && tcp.connected() && vr::millis() - t0 < 3000) {
    n += tcp.read(reply + n, sizeof(reply) - 1 - n, 100);
  }
  reply[n] = 0;
  int status = 0;   // "HTTP/1.1 200 OK"
  for (const char* p = strchr(reply, ' '); p && *++p >= '0' && *p <= '9';) status = status * 10 + (*p - '0');
  const char* body = strstr(reply, "\r\n\r\n");
  body = body ? body + 4 : "";
  char line[64];
  size_t k = strcspn(body, "\r\n");
  k = k < sizeof(line) - 1 ? k : sizeof(line) - 1;
  memcpy(line, body, k);
  line[k] = 0;
  vr::log::info("NET http %d %s", status, line);
}
}  // namespace

VR_APP() {
  vr::net::on_change([](bool) { g_changed = true; });
#if VR_NET_W5500
  while (vr::net::begin(vr::net::W5500{spi, kEthCs}) == vr::Err::Invalid) {   // a missing network cable only takes longer
    vr::log::error("NET no W5500, trying again");
    vr::delay_ms(2000);
  }
#else
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) == vr::Err::Invalid) vr::log::fatal("NET no Wi-Fi name");   // a slow router only takes longer
#endif
  g_changed = false;   // the first "up" came during begin()
  if (vr::net::up()) {
    vr::log::info("NET up %s via %s", vr::net::ip(), vr::net::link());
    get();
  }
  vr::Every every{5000};
  for (;;) {
    const bool up = vr::net::up();   // on STM32 this also looks after the link and the DHCP lease
    if (g_changed) {
      g_changed = false;
      vr::log::info("NET %s", up ? "back" : "lost");
    }
    if (every && up) get();
    vr::delay_ms(10);
  }
}
