// Web server mode on the ESP32 family with ESP-IDF's esp_http_server: a dashboard page at / that a browser
// on the same network opens, and a JSON API it uses. GET /api/status answers the uptime, the LED, the request
// count and the free heap; POST /api/led takes {"on": true|false} (parsed with cJSON) and answers the new state.
// Several connections at once (esp_http_server's own task); anything else is 404. The network comes up with
// vr::net::begin (Wi-Fi on hardware, the emulated Ethernet in the simulator).
#include <verino.h>
#include <verino_net.h>

#include <atomic>

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif
#ifndef LED_PIN
#define LED_PIN 2
#endif

namespace {

vr::Pin led{LED_PIN, vr::Output};
std::atomic<bool> led_on{false};
std::atomic<unsigned> requests{0};

const char kPage[] = R"html(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Verino device</title>
<style>body{font:16px system-ui;margin:2em;max-width:28em}b{font-size:1.4em}button{font-size:1em;padding:.5em 1.2em}</style>
</head><body><h1>Verino device</h1>
<p>Uptime <b id="up">-</b> s &middot; requests <span id="n">-</span> &middot; free heap <span id="heap">-</span> KB</p>
<p>LED <b id="led">-</b> <button onclick="set(true)">On</button> <button onclick="set(false)">Off</button></p>
<script>
let busy=false;   // one request at a time, given up after 3 s: a device that went away must not pile them up
async function poll(){if(busy)return;busy=true;
 try{const s=await (await fetch('/api/status',{signal:AbortSignal.timeout(3000)})).json();
 up.textContent=(s.uptime_ms/1000).toFixed(0);n.textContent=s.requests;heap.textContent=s.heap_free_kb;
 led.textContent=s.led?'on':'off';}catch(e){led.textContent='?';}finally{busy=false;}}
async function set(on){await fetch('/api/led',{method:'POST',headers:{'Content-Type':'application/json'},
 body:JSON.stringify({on})});poll();}
poll();setInterval(poll,1000);
</script></body></html>)html";

esp_err_t send_json(httpd_req_t* req, cJSON* obj) {
  char* text = cJSON_PrintUnformatted(obj);
  cJSON_Delete(obj);
  if (text == nullptr) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "application/json");
  const esp_err_t e = httpd_resp_sendstr(req, text);
  cJSON_free(text);
  return e;
}

esp_err_t page(httpd_req_t* req) {
  ++requests;
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, kPage, sizeof(kPage) - 1);
}

esp_err_t status(httpd_req_t* req) {
  ++requests;
  cJSON* s = cJSON_CreateObject();
  cJSON_AddNumberToObject(s, "uptime_ms", vr::millis());
  cJSON_AddBoolToObject(s, "led", led_on.load());
  cJSON_AddNumberToObject(s, "requests", requests.load());
  cJSON_AddNumberToObject(s, "heap_free_kb", heap_caps_get_free_size(MALLOC_CAP_DEFAULT) / 1024);
  return send_json(req, s);
}

esp_err_t set_led(httpd_req_t* req) {
  ++requests;
  char body[128];
  if (req->content_len >= sizeof(body)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body too long");
  int got = 0;
  while (got < int(req->content_len)) {
    const int r = httpd_req_recv(req, body + got, req->content_len - got);
    if (r <= 0) return ESP_FAIL;
    got += r;
  }
  body[got] = 0;
  cJSON* in = cJSON_Parse(body);
  const cJSON* on = in ? cJSON_GetObjectItemCaseSensitive(in, "on") : nullptr;
  if (!cJSON_IsBool(on)) {
    cJSON_Delete(in);
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "want {\"on\": true|false}");
  }
  led_on = cJSON_IsTrue(on);
  cJSON_Delete(in);
  led.write(led_on.load());
  vr::log::info("WEB led %s", led_on.load() ? "on" : "off");
  cJSON* out = cJSON_CreateObject();
  cJSON_AddBoolToObject(out, "led", led_on.load());
  return send_json(req, out);
}

}  // namespace

VR_APP() {
  led.begin();
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) != vr::Err::Ok) vr::log::fatal("WEB no network");

  httpd_handle_t server = nullptr;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  // Browsers keep connections open (keep-alive) and a few tabs fill esp_http_server's sockets
  // (max_open_sockets 7); without this the next connection is refused and the page stops updating.
  config.lru_purge_enable = true;
  if (httpd_start(&server, &config) != ESP_OK) vr::log::fatal("WEB cannot start the server");
  const httpd_uri_t routes[] = {
      {.uri = "/", .method = HTTP_GET, .handler = page, .user_ctx = nullptr},
      {.uri = "/api/status", .method = HTTP_GET, .handler = status, .user_ctx = nullptr},
      {.uri = "/api/led", .method = HTTP_POST, .handler = set_led, .user_ctx = nullptr},
  };
  for (const auto& r : routes) httpd_register_uri_handler(server, &r);
  vr::log::info("WEB open http://%s/", vr::net::ip());
  for (;;) vr::delay_ms(1000);   // the server runs in its own task
}
