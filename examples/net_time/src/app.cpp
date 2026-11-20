// Network time example: one call sets the clock over SNTP; after that time() and the C time functions give
// the wall-clock time, kept in step by SNTP. Same code on Wi-Fi hardware and in the simulator.
#include <verino.h>
#include <verino_net.h>

#include <ctime>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

VR_APP() {
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("TIME no network");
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
    vr::delay_ms(10);
  }
}
