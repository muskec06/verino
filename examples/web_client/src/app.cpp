// Web client on the ESP32 family with ESP-IDF's esp_http_client and cJSON: at start the device fetches its
// settings from a REST server (GET /api/config: {"interval_ms": n, "threshold_c": x}), then posts a reading
// every interval (POST /api/readings: {"device", "seq", "temp_c", "alarm"}) and logs the server's status.
// The temperature is a made-up ramp (20.0 C + 0.5 C per reading) so the run is repeatable; put a sensor
// driver there. API_BASE is the server; in the simulator Simora's HTTP stub answers at 10.0.2.100.
#include <verino.h>
#include <verino_net.h>

#include <algorithm>
#include <cstring>

#include <cJSON.h>
#include <esp_http_client.h>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif
#ifndef API_BASE
#define API_BASE "http://10.0.2.100"
#endif

namespace {

struct Body {
  char text[256];   // longer answers are cut here (and then fail to parse: the defaults stay)
  size_t n;
};

esp_err_t on_event(esp_http_client_event_t* e) {   // collects the response body
  if (e->event_id == HTTP_EVENT_ON_DATA && e->user_data) {
    auto* b = static_cast<Body*>(e->user_data);
    const size_t k = std::min(size_t(e->data_len), sizeof(b->text) - 1 - b->n);
    memcpy(b->text + b->n, e->data, k);
    b->n += k;
    b->text[b->n] = 0;
  }
  return ESP_OK;
}

// One request; returns the HTTP status (or -1) and the body in `out`.
int request(esp_http_client_method_t method, const char* path, const char* json, Body& out) {
  char url[96];
  vr::format(url, sizeof(url), "%s%s", API_BASE, path);
  out.n = 0;
  out.text[0] = 0;
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.method = method;
  cfg.timeout_ms = 3000;
  cfg.event_handler = on_event;
  cfg.user_data = &out;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) return -1;   // out of memory
  if (json) {
    esp_http_client_set_header(c, "Content-Type", "application/json");
    esp_http_client_set_post_field(c, json, int(strlen(json)));
  }
  const esp_err_t e = esp_http_client_perform(c);
  const int status = e == ESP_OK ? esp_http_client_get_status_code(c) : -1;
  esp_http_client_cleanup(c);
  return status;
}

}  // namespace

VR_APP() {
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("CLIENT no network");

  uint32_t interval_ms = 5000;
  double threshold_c = 30.0;
  Body body;
  const int st = request(HTTP_METHOD_GET, "/api/config", nullptr, body);
  cJSON* cfg = st == 200 ? cJSON_Parse(body.text) : nullptr;
  const cJSON* iv = cJSON_GetObjectItemCaseSensitive(cfg, "interval_ms");
  const cJSON* th = cJSON_GetObjectItemCaseSensitive(cfg, "threshold_c");
  if (cJSON_IsNumber(iv) && cJSON_IsNumber(th)) {
    interval_ms = uint32_t(iv->valuedouble);
    threshold_c = th->valuedouble;
    vr::log::info("CLIENT config interval %u ms, threshold %.1f C", unsigned(interval_ms), threshold_c);
  } else {
    vr::log::warn("CLIENT no config (status %d): defaults %u ms, %.1f C", st, unsigned(interval_ms), threshold_c);
  }
  cJSON_Delete(cfg);

  vr::Every every{interval_ms};
  for (unsigned seq = 1;; seq++) {
    while (!every) vr::delay_ms(10);
    const double temp_c = 20.0 + 0.5 * seq;
    cJSON* r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "device", "verino-1");
    cJSON_AddNumberToObject(r, "seq", seq);
    cJSON_AddNumberToObject(r, "temp_c", temp_c);
    cJSON_AddBoolToObject(r, "alarm", temp_c > threshold_c);
    char* json = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    const int s = json ? request(HTTP_METHOD_POST, "/api/readings", json, body) : -1;   // null: out of memory
    cJSON_free(json);
    vr::log::info("CLIENT reading %u sent (%.1f C), status %d", seq, temp_c, s);
  }
}
