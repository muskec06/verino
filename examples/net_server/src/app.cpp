// A web server on the device: GET /status answers "device ok n=<requests>", POST /led with "on" or "off"
// switches the LED and answers "led on" / "led off", anything else is 404. One connection at a time, polled
// from the loop with vr::net::TcpServer. The same code on ESP32 (Wi-Fi on hardware, the emulated Ethernet in
// the simulator) and on STM32 with a W5500 Ethernet module on SPI1; only the begin() line differs.
#include <verino.h>
#include <verino_net.h>

#include <cstdlib>
#include <cstring>

#ifndef VR_WIFI_SSID
#define VR_WIFI_SSID ""
#define VR_WIFI_PASSWORD ""
#endif
#ifndef LED_PIN
#define LED_PIN 2
#endif

namespace {
#if VR_NET_W5500
// W5500 module: SCK PA5, MISO PA6, MOSI PA7, CS PA4 (BlackPill). No reset pin wired.
vr::Spi spi{{1, 0 * 16 + 5, 0 * 16 + 7, 0 * 16 + 6}};
constexpr vr::PinId kEthCs = 0 * 16 + 4;
#endif
vr::Pin led{LED_PIN, vr::Output};
vr::net::TcpServer web;
unsigned requests = 0;

void reply(vr::net::Tcp& c, const char* status, const char* body) {
  char head[112];
  vr::format(head, sizeof(head),
             "HTTP/1.1 %s\r\nContent-Type: text/plain\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", status,
             unsigned(strlen(body)));
  c.write(head);
  c.write(body);
}

// Reads the request head and its body (Content-Length); serves it; closes the connection.
void serve(vr::net::Tcp& c) {
  char req[384];
  size_t n = 0;
  req[0] = 0;
  for (uint32_t t0 = vr::millis(); n < sizeof(req) - 1 && vr::millis() - t0 < 2000;) {
    n += c.read(req + n, sizeof(req) - 1 - n, 100);
    req[n] = 0;
    const char* end = strstr(req, "\r\n\r\n");
    if (!end) continue;
    const char* cl = strstr(req, "Content-Length:");
    const size_t want = cl ? size_t(atoi(cl + 15)) : 0;
    if (size_t(req + n - (end + 4)) >= want) break;
  }
  const char* body = strstr(req, "\r\n\r\n");
  body = body ? body + 4 : "";
  ++requests;
  if (strncmp(req, "GET /status ", 12) == 0) {
    char text[32];
    vr::format(text, sizeof(text), "device ok n=%u", requests);
    reply(c, "200 OK", text);
  } else if (strncmp(req, "POST /led ", 10) == 0 && (strncmp(body, "on", 2) == 0 || strncmp(body, "off", 3) == 0)) {
    const bool on = body[1] == 'n';
    led.write(on);
    reply(c, "200 OK", on ? "led on" : "led off");
  } else {
    reply(c, "404 Not Found", "not found");
  }
  char line[64];
  const size_t k = strcspn(req, "\r");
  memcpy(line, req, k < sizeof(line) - 1 ? k : sizeof(line) - 1);
  line[k < sizeof(line) - 1 ? k : sizeof(line) - 1] = 0;
  vr::log::info("NET served %s", line);
  c.close();
}
}  // namespace

VR_APP() {
  led.begin();
#if VR_NET_W5500
  while (vr::net::begin(vr::net::W5500{spi, kEthCs}) == vr::Err::Invalid) {   // a missing network cable only takes longer
    vr::log::error("NET no W5500, trying again");
    vr::delay_ms(2000);
  }
#else
  if (vr::net::begin({VR_WIFI_SSID, VR_WIFI_PASSWORD}) == vr::Err::Invalid) vr::log::fatal("NET no Wi-Fi name");   // a slow router only takes longer
#endif
  bool listening = false;
  for (;;) {
    if (!listening && vr::net::up() && web.begin(80) == vr::Err::Ok) {
      listening = true;
      vr::log::info("NET listening on %s:80", vr::net::ip());
    }
    vr::net::Tcp c;
    if (web.accept(c, 50) == vr::Err::Ok) serve(c);
  }
}
