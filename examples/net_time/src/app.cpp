// Network time example: one call sets the clock over SNTP; after that time() and the C time functions give
// the wall-clock time, kept in step by SNTP. Same code on Wi-Fi hardware, in the simulator and on STM32 with a
// W5500 Ethernet module on SPI1 (only the begin() line differs).
#include <verino.h>
#include <verino_net.h>

#include <ctime>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

#if VR_NET_W5500
namespace {
vr::Spi spi{{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6}};   // SCK PA5, MOSI PA7, MISO PA6; CS PA4
}
#endif

VR_APP() {
#if VR_NET_W5500
  if (vr::net::begin(vr::net::W5500{spi, 0 * 16 + 4}) != vr::Err::Ok) vr::log::fatal("TIME no network");
#else
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("TIME no network");
#endif
  while (vr::net::sync_time("pool.ntp.org", 10000) != vr::Err::Ok) vr::log::warn("TIME no answer yet");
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
