// ESP-NOW example: a broadcast "hello <n>" every second; a "ping" from any device gets a unicast "pong" back,
// and the log says whether that device acknowledged it. Packets are handled in the main loop: the receive
// callback only copies them (it runs in the network task).
#include <verino.h>
#include <verino_espnow.h>

#include <cstring>

namespace {
struct Inbox {
  vr::espnow::Mac from;
  char text[64];
  volatile bool full = false;
} g_inbox;

void on_packet(const vr::espnow::Mac& from, const uint8_t* data, size_t n) {
  if (g_inbox.full) return;   // the main loop has not taken the last one yet: drop (ESP-NOW is lossy anyway)
  n = n < sizeof(g_inbox.text) - 1 ? n : sizeof(g_inbox.text) - 1;
  memcpy(g_inbox.text, data, n);
  g_inbox.text[n] = 0;
  g_inbox.from = from;
  g_inbox.full = true;
}
}  // namespace

VR_APP() {
  if (vr::espnow::begin() != vr::Err::Ok) vr::log::fatal("NOW no radio");
  vr::espnow::on_receive(on_packet);
  char me[18];
  vr::espnow::text(vr::espnow::mac(), me);
  vr::log::info("NOW ready as %s", me);
  vr::Every every{1000};
  unsigned n = 0;
  for (;;) {
    if (every) {
      char hello[24];
      vr::format(hello, sizeof(hello), "hello %u", ++n);
      vr::espnow::send(vr::espnow::kBroadcast, hello);
    }
    if (g_inbox.full) {
      char from[18];
      vr::espnow::text(g_inbox.from, from);
      vr::log::info("NOW from %s: %s", from, g_inbox.text);
      if (strcmp(g_inbox.text, "ping") == 0) {
        const vr::Err e = vr::espnow::send(g_inbox.from, "pong");
        vr::log::info("NOW pong to %s: %s", from, e == vr::Err::Ok ? "delivered" : "no answer");
      }
      g_inbox.full = false;
    }
    vr::delay_ms(10);
  }
}
