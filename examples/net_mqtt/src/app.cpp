// MQTT example: network up with one call, then Verino's MQTT client (vr::net::Mqtt). Publishes "online"
// (retained, QoS 1) and a counter every 2 s to verino/demo/...; logs commands from verino/demo/cmd and
// connects again when the broker goes away. The same code on ESP32 (Wi-Fi on hardware, the emulated Ethernet
// in the simulator, or a W5500 through ESP-IDF's driver) and on STM32 with a W5500 on SPI1; only the
// begin() line differs. On ESP32, ESP-IDF's esp-mqtt (QoS 2, TLS) works as well, over Wi-Fi or the W5500.
#include <verino.h>
#include <verino_mqtt.h>
#include <verino_net.h>

#include <cstring>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif
#ifndef MQTT_HOST
#define MQTT_HOST "10.0.2.100"
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 1883
#endif

namespace {
vr::net::Mqtt mqtt;

#if VR_NET_W5500
vr::Spi spi{{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6}};   // SCK PA5, MOSI PA7, MISO PA6; CS PA4
constexpr vr::PinId kEthCs = 0 * 16 + 4;
#elif defined(NET_USE_W5500)
#ifndef NET_W5500_BUS   // ESP32 VSPI: SCK GPIO18, MOSI GPIO23, MISO GPIO19; CS GPIO5 (the ESP32-C3 env sets its own)
#define NET_W5500_BUS 3
#define NET_W5500_SCK 18
#define NET_W5500_MOSI 23
#define NET_W5500_MISO 19
#define NET_W5500_CS 5
#endif
vr::Spi spi{{NET_W5500_BUS, NET_W5500_SCK, NET_W5500_MOSI, NET_W5500_MISO}};
constexpr vr::PinId kEthCs = NET_W5500_CS;
#endif

void on_command(const char*, const uint8_t* data, size_t n) {
  char text[64];
  n = n < sizeof(text) - 1 ? n : sizeof(text) - 1;
  memcpy(text, data, n);
  text[n] = 0;
  vr::log::info("MQTT cmd %s", text);
}

bool connect() {
  vr::net::Mqtt::Options opt;
  opt.client_id = "verino-demo";
  opt.will_topic = "verino/demo/status";   // the broker says "offline" if the device disappears
  opt.will_payload = "offline";
  opt.will_retain = true;
  if (mqtt.connect(MQTT_HOST, MQTT_PORT, opt) != vr::Err::Ok) return false;
  mqtt.subscribe("verino/demo/cmd", 1);
  mqtt.publish("verino/demo/status", "online", 1, true);
  vr::log::info("MQTT connected");
  return true;
}
}  // namespace

VR_APP() {
#if VR_NET_W5500 || defined(NET_USE_W5500)
  while (vr::net::begin(vr::net::W5500{spi, kEthCs}) == vr::Err::Invalid) {   // a missing network cable only takes longer
    vr::log::error("NET no W5500, trying again");
    vr::delay_ms(2000);
  }
#else
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) == vr::Err::Invalid) vr::log::fatal("NET no Wi-Fi name");   // a slow router only takes longer
#endif
  mqtt.on_message(on_command);
  connect();
  vr::Every every{2000};
  vr::Every retry{3000};
  unsigned n = 0;
  for (;;) {
    if (mqtt.connected()) {
      if (mqtt.poll() != vr::Err::Ok) vr::log::info("MQTT disconnected");
    } else if (retry && vr::net::up()) {
      connect();
    }
    if (every && mqtt.connected()) {
      char payload[16];
      vr::format(payload, sizeof(payload), "%u", ++n);
      mqtt.publish("verino/demo/count", payload);
    }
    vr::net::up();   // STM32: looks after the link and the DHCP lease
    vr::delay_ms(10);
  }
}
