// Live web dashboard with WebSocket, the Verino way: one app for an ESP32 (Wi-Fi; Ethernet in the simulator)
// and a BlackPill with a W5500. verino_web.h serves the page at / and pushes the pot voltage, the LED and the
// uptime to every open page over /ws (when the pot moves by 20 mV or more, and once a second); the page's
// LED switch sends "led:1" / "led:0" back on the same connection and every page sees the change at once.
// The page is web/index.html (light and dark; the value, a bar and the last minute as a line, drawn in the
// browser), gzip-compressed into include/web_assets.h at build time: 2.8 KB of HTML costs 1.5 KB of flash.
// GET /api/status gives the same JSON for scripts. No heap: the server's buffers are fixed (VR_WEB_*).
#include <verino.h>
#include <verino_net.h>
#define VR_WEB_SOCKETS 3   // pages open at once (a phone and a computer, and a reload); +2 for HTTP, +1 listener: 6 of a W5500's 8 sockets
#include <verino_web.h>

#include "pins.h"
#include "web_assets.h"   // web/index.html, gzip-compressed at build time (tools/web_assets.py)

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif

namespace {

#if VR_NET_W5500
// W5500 module: SCK PA5, MISO PA6, MOSI PA7, CS PA4 (BlackPill, as examples/net_http). No reset pin wired.
vr::Spi spi{{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6}};
constexpr vr::PinId kEthCs = 0 * 16 + 4;
#endif

vr::Pin led{pins::LED, vr::Output};
vr::AnalogIn pot{pins::POT};
vr::net::WebServer web;
bool led_on = false;
int pot_mv = -1;


void state_json(char* out, size_t n) {
  vr::format(out, n, "{\"mv\":%d,\"led\":%s,\"up\":%u}", pot_mv, led_on ? "true" : "false", unsigned(vr::millis()));
}

void push() {
  char j[64];
  state_json(j, sizeof(j));
  web.broadcast(j);
}

void status(const vr::net::Request&, vr::net::Response& r) {
  char j[64];
  state_json(j, sizeof(j));
  r.send(200, "application/json", j);
}

void on_message(int client, const char* text, size_t n) {
  if (n == 5 && memcmp(text, "led:", 4) == 0 && (text[4] == '0' || text[4] == '1')) {
    led_on = text[4] == '1';
    led.write(led_on);
    vr::log::info("WS client %d: led %s", client, led_on ? "on" : "off");
    push();   // every page sees it now
  } else {
    web.send(client, "{\"error\":\"want led:0 or led:1\"}");
  }
}

void on_event(int client, bool up) {
  vr::log::info("WS client %d %s (%d open)", client, up ? "connected" : "left", web.clients());
  if (up) push();   // the new page gets the state at once
}

}  // namespace

VR_APP() {
  led.begin();
#if VR_NET_W5500
  while (vr::net::begin(vr::net::W5500{spi, kEthCs}) == vr::Err::Invalid) {   // a missing network cable only takes longer
    vr::log::error("WEB no W5500, trying again");
    vr::delay_ms(2000);
  }
#else
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) == vr::Err::Invalid) vr::log::fatal("WEB no Wi-Fi name");   // a slow router only takes longer
#endif
  pot_mv = int(pot.read_mv().value_or(0));   // a page that connects first gets a real value
  web.asset("/", web_assets::index_html_type, web_assets::index_html, sizeof(web_assets::index_html));
  web.on("GET", "/api/status", status);
  web.websocket("/ws", on_message, on_event);
  bool listening = false;
  vr::Every sample{100}, beat{1000};
  for (;;) {
    if (!listening && vr::net::up() && web.begin(80) == vr::Err::Ok) {
      listening = true;
      vr::log::info("WEB open http://%s/", vr::net::ip());
    }
    web.poll();
    if (sample) {
      const int mv = int(pot.read_mv().value_or(0));
      if (pot_mv < 0 || mv - pot_mv >= 20 || pot_mv - mv >= 20) {
        pot_mv = mv;
        push();
      }
    }
    if (beat) push();
    vr::delay_ms(1);
  }
}
