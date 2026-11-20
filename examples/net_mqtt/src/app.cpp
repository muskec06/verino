// MQTT example: network up with one call, then ESP-IDF's MQTT client as usual. Publishes "online" (retained)
// and a counter every 2 s to verino/demo/...; logs commands from verino/demo/cmd. Same code on Wi-Fi and
// on the simulator.
#include <verino.h>
#include <verino_net.h>

#include "mqtt_client.h"

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

namespace {
esp_mqtt_client_handle_t g_mqtt = nullptr;
volatile bool g_connected = false;

void on_mqtt(void*, esp_event_base_t, int32_t id, void* data) {
  auto* e = static_cast<esp_mqtt_event_handle_t>(data);
  switch (static_cast<esp_mqtt_event_id_t>(id)) {
    case MQTT_EVENT_CONNECTED:
      g_connected = true;
      esp_mqtt_client_subscribe(g_mqtt, "verino/demo/cmd", 1);
      esp_mqtt_client_publish(g_mqtt, "verino/demo/status", "online", 0, 1, 1);
      vr::log::info("MQTT connected");
      break;
    case MQTT_EVENT_DISCONNECTED:
      g_connected = false;
      vr::log::info("MQTT disconnected");
      break;
    case MQTT_EVENT_DATA:
      vr::log::info("MQTT cmd %.*s", e->data_len, e->data);
      break;
    default:
      break;
  }
}
}  // namespace

VR_APP() {
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("NET no network");
  esp_mqtt_client_config_t cfg = {};
  cfg.broker.address.uri = MQTT_URL;
  g_mqtt = esp_mqtt_client_init(&cfg);
  esp_mqtt_client_register_event(g_mqtt, MQTT_EVENT_ANY, on_mqtt, nullptr);
  esp_mqtt_client_start(g_mqtt);
  vr::Every every{2000};
  unsigned n = 0;
  for (;;) {
    if (every && g_connected) {
      char payload[16];
      vr::format(payload, sizeof(payload), "%u", ++n);
      esp_mqtt_client_publish(g_mqtt, "verino/demo/count", payload, 0, 0, 0);
    }
    vr::delay_ms(10);
  }
}
