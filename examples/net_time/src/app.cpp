// Network time example: one call sets the clock over SNTP; after that time() and the C time functions give
// the wall-clock time, kept in step by SNTP. Same code on Wi-Fi hardware, in the simulator and on STM32 with a
// W5500 Ethernet module (STM32 SPI1; ESP32 VSPI through ESP-IDF's driver). Only the begin() line differs.
#include <verino.h>
#include <verino_net.h>

#include <ctime>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

namespace {
#if defined(VR_BACKEND_NRF52)
vr::Spi spi{{3, 1 * 32 + 15, 1 * 32 + 13, 1 * 32 + 14}};   // nRF52840 DK, SPIM3: SCK P1.15, MOSI P1.13, MISO P1.14; CS P1.12
constexpr vr::PinId kEthCs = 1 * 32 + 12;
#elif VR_NET_W5500
vr::Spi spi{{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6}};   // SCK PA5, MOSI PA7, MISO PA6; CS PA4
constexpr vr::PinId kEthCs = 0 * 16 + 4;
#elif defined(NET_USE_W5500)
#ifndef NET_W5500_BUS   // ESP32 VSPI: SCK 18, MOSI 23, MISO 19; CS 5 (the ESP32-C3 env sets its own)
#define NET_W5500_BUS 3
#define NET_W5500_SCK 18
#define NET_W5500_MOSI 23
#define NET_W5500_MISO 19
#define NET_W5500_CS 5
#endif
vr::Spi spi{{NET_W5500_BUS, NET_W5500_SCK, NET_W5500_MOSI, NET_W5500_MISO}};
constexpr vr::PinId kEthCs = NET_W5500_CS;
#endif
}  // namespace

VR_APP() {
#if VR_NET_W5500 || defined(NET_USE_W5500)
  while (vr::net::begin(vr::net::W5500{spi, kEthCs}) == vr::Err::Invalid) {   // a missing network cable only takes longer
    vr::log::error("TIME no W5500, trying again");
    vr::delay_ms(2000);
  }
#else
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) == vr::Err::Invalid) vr::log::fatal("TIME no Wi-Fi name");   // a slow router only takes longer
#endif
  while (vr::net::sync_time("pool.ntp.org", 10000) != vr::Err::Ok) {
    vr::log::warn("TIME no answer yet");
    vr::delay_ms(1000);
  }
  vr::Every every{2000};
  for (;;) {
    if (every) {
      time_t t = time(nullptr);
      tm utc{};
      gmtime_r(&t, &utc);
      char text[24];
      strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &utc);
      vr::log::info("TIME %s UTC", text);
    }
    vr::net::up();   // STM32: looks after the link, the lease and the hourly SNTP query
    vr::delay_ms(10);
  }
}
