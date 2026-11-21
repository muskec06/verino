// Verino MQTT client (opt-in: #include <verino_mqtt.h>). Apache-2.0.
//
// MQTT 3.1.1 over vr::net::Tcp, so the same code runs on ESP32 (Wi-Fi or the simulator's Ethernet), on
// STM32 with a W5500 and in the native build (decision D-052). Header-only, no heap: one buffer of
// VR_MQTT_BUFFER bytes (default 512) holds the packet being sent or received; larger incoming messages are
// skipped with a warning, larger outgoing ones give Err::Invalid.
//
// What it does: CONNECT (client id, keep-alive, clean session, user/password, last will), PUBLISH QoS 0 and 1
// (QoS 1 waits for PUBACK), SUBSCRIBE QoS 0/1 (waits for SUBACK), incoming PUBLISH QoS 0/1 (PUBACK sent)
// to one handler, PINGREQ when idle (see poll()). No QoS 2, no TLS (on ESP32, ESP-IDF's esp-mqtt
// does both over Wi-Fi). No background task: call poll() in the loop; it reads what came and keeps the
// connection alive. After a lost connection connected() is false: call connect() again.
//
//   vr::net::Mqtt mqtt;
//   mqtt.on_message([](const char* topic, const uint8_t* data, size_t n) { ... });
//   if (mqtt.connect("10.0.2.100") == vr::Err::Ok) mqtt.subscribe("dev/cmd");
//   for (;;) { mqtt.poll(); if (every) mqtt.publish("dev/count", "1"); }
#pragma once
#include <cstring>

#include "verino_net.h"

#ifndef VR_MQTT_BUFFER
#define VR_MQTT_BUFFER 512
#endif

namespace verino::net {

struct MqttOptions {
  const char* client_id = nullptr;   // nullptr: "verino-" and a number from the clock
  uint16_t keep_alive_s = 30;
  const char* user = nullptr;
  const char* password = nullptr;
  const char* will_topic = nullptr;  // sent by the broker when the connection is lost without disconnect()
  const char* will_payload = "";
  bool will_retain = false;
  bool clean_session = true;
  uint32_t io_timeout_ms = 5000;     // inside one packet: how long without a byte before the link counts as lost
};

class Mqtt {
 public:
  using Handler = void (*)(const char* topic, const uint8_t* payload, size_t n);
  using HandlerCtx = void (*)(const char* topic, const uint8_t* payload, size_t n, void* ctx);

  using Options = MqttOptions;

  Mqtt() = default;
  Mqtt(const Mqtt&) = delete;
  Mqtt& operator=(const Mqtt&) = delete;

  // Err::Ok after CONNACK "accepted"; Err::Timeout without an answer or when the host does not answer;
  // Err::Invalid while the network is down, for an unknown host or a refused connection (bad id, user or
  // password: the broker's code is logged); Err::Busy when already connected.
  Err connect(const char* host, uint16_t port = 1883, const Options& opt = Options(), uint32_t timeout_ms = 5000) {
    if (up_) return Err::Busy;
    if (Err e = tcp_.connect(host, port, timeout_ms); e != Err::Ok) return e;
    keep_ms_ = uint32_t(opt.keep_alive_s) * 1000;
    io_ms_ = opt.io_timeout_ms ? opt.io_timeout_ms : 5000;
    char id[24];
    const char* cid = opt.client_id;
    if (!cid) {
      format(id, sizeof(id), "verino-%u", unsigned(millis() & 0xFFFF));
      cid = id;
    }
    uint8_t flags = opt.clean_session ? 0x02 : 0;
    if (opt.will_topic) flags |= 0x04 | (opt.will_retain ? 0x20 : 0);
    if (opt.user) flags |= 0x80;
    if (opt.user && opt.password) flags |= 0x40;
    Out o(buf_);
    o.str("MQTT");
    o.byte(4);   // protocol level 3.1.1
    o.byte(flags);
    o.u16(opt.keep_alive_s);
    o.str(cid);
    if (opt.will_topic) {
      o.str(opt.will_topic);
      o.str(opt.will_payload ? opt.will_payload : "");
    }
    if (opt.user) o.str(opt.user);
    if (opt.user && opt.password) o.str(opt.password);
    if (!o.ok || !send(0x10, o.n)) return fail(Err::Invalid);
    uint8_t type = 0;
    size_t n = 0;
    if (!receive(&type, &n, timeout_ms) || type >> 4 != 2 || n != 2) return fail(Err::Timeout);
    if (buf_[1] != 0) {
      log::error("mqtt: %s:%u refused the connection (code %u)", host, unsigned(port), unsigned(buf_[1]));
      return fail(Err::Invalid);
    }
    up_ = true;
    last_tx_ = last_rx_ = millis();
    ping_out_ = false;
    return Err::Ok;
  }

  // QoS 0: Err::Ok once handed to the network. QoS 1: Err::Ok after the broker's PUBACK (timeout_ms).
  // Err::Invalid when not connected or the message does not fit VR_MQTT_BUFFER; Err::Timeout without PUBACK.
  Err publish(const char* topic, const void* payload, size_t n, int qos = 0, bool retain = false,
              uint32_t timeout_ms = 3000) {
    if (!up_ || qos < 0 || qos > 1) return Err::Invalid;
    Out o(buf_);
    o.str(topic);
    const uint16_t id = qos ? next_id() : 0;
    if (qos) o.u16(id);
    o.raw(payload, n);
    if (!o.ok) return Err::Invalid;
    if (!send(uint8_t(0x30 | (qos << 1) | (retain ? 1 : 0)), o.n)) return Err::Invalid;
    return qos ? wait_ack(4, id, timeout_ms) : Err::Ok;
  }
  Err publish(const char* topic, const char* text, int qos = 0, bool retain = false) {
    return publish(topic, text, strlen(text), qos, retain);
  }

  // One filter (+ and # allowed). Err::Ok after SUBACK grants it; Err::Invalid when refused or not connected.
  Err subscribe(const char* filter, int qos = 0, uint32_t timeout_ms = 3000) {
    if (!up_ || qos < 0 || qos > 1) return Err::Invalid;
    Out o(buf_);
    const uint16_t id = next_id();
    o.u16(id);
    o.str(filter);
    o.byte(uint8_t(qos));
    if (!o.ok || !send(0x82, o.n)) return Err::Invalid;
    return wait_ack(9, id, timeout_ms);
  }

  void on_message(Handler h) {
    handler_ = h;
    handler_ctx_ = nullptr;
  }
  void on_message(HandlerCtx h, void* ctx) {
    handler_ctx_ = h;
    ctx_ = ctx;
    handler_ = nullptr;
  }

  // Reads what came (messages go to the handler) and pings when idle. Err::Ok, or Err::Timeout when the
  // broker stopped answering / the connection broke (then connected() is false).
  Err poll() {
    if (!up_) return Err::Invalid;
    while (up_ && tcp_.available()) {
      uint8_t type;
      size_t n;
      if (!receive(&type, &n, io_ms_)) return fail(Err::Timeout);
      handle(type, n);
    }
    if (up_ && !tcp_.connected()) return fail(Err::Timeout);
    const uint32_t now = millis();
    if (up_ && keep_ms_) {
      // A ping when we sent nothing for half the keep-alive (MQTT's rule), and also when the broker said
      // nothing for a whole keep-alive: an app that publishes often would otherwise never ping, and a link
      // that died without a reset would only show after TCP gives up (minutes on lwIP).
      if (ping_out_ && now - last_rx_ > keep_ms_ + keep_ms_ / 2) return fail(Err::Timeout);
      if (!ping_out_ && (now - last_tx_ >= keep_ms_ / 2 || now - last_rx_ >= keep_ms_)) {
        if (!send(0xC0, 0)) return fail(Err::Timeout);
        ping_out_ = true;
      }
    }
    return up_ ? Err::Ok : Err::Timeout;
  }

  bool connected() const { return up_; }

  void disconnect() {
    if (up_) send(0xE0, 0);
    up_ = false;
    tcp_.close();
  }

 private:
  struct Out {   // builds a packet body after the room left for the fixed header
    explicit Out(uint8_t* b) : p(b + 5) {}
    uint8_t* p;
    size_t n = 0;
    bool ok = true;
    void byte(uint8_t v) {
      if (n + 1 > VR_MQTT_BUFFER - 5) ok = false;
      else p[n++] = v;
    }
    void u16(uint16_t v) {
      byte(uint8_t(v >> 8));
      byte(uint8_t(v));
    }
    void raw(const void* d, size_t k) {
      if (n + k > VR_MQTT_BUFFER - 5) {
        ok = false;
        return;
      }
      memcpy(p + n, d, k);
      n += k;
    }
    void str(const char* s) {
      const size_t k = strlen(s);
      if (k > 0xFFFF) {
        ok = false;
        return;
      }
      u16(uint16_t(k));
      raw(s, k);
    }
  };

  // Puts the fixed header in front of the body at buf_ + 5 and sends the packet.
  bool send(uint8_t first, size_t body) {
    uint8_t len[4];
    size_t k = 0;
    size_t v = body;
    do {
      len[k] = uint8_t(v % 128);
      v /= 128;
      if (v) len[k] |= 0x80;
      ++k;
    } while (v && k < 4);
    uint8_t* start = buf_ + 5 - 1 - k;
    start[0] = first;
    memcpy(start + 1, len, k);
    const size_t total = 1 + k + body;
    if (tcp_.write(start, total) != total) {
      up_ = false;
      return false;
    }
    last_tx_ = millis();
    return true;
  }

  // n bytes; false when the connection broke or no byte came for idle_ms (the wait starts again with each
  // piece, so a slow link that keeps moving is not cut off).
  bool read_exact(uint8_t* p, size_t n, uint32_t idle_ms) {
    uint32_t t0 = millis();
    while (n) {
      const size_t k = tcp_.read(p, n, 10);
      if (k) {
        p += k;
        n -= k;
        t0 = millis();
        continue;
      }
      if (!tcp_.connected() || millis() - t0 >= idle_ms) return false;
    }
    return true;
  }

  // One packet: type byte in *type, body (cut to the buffer; the rest skipped) in buf_, its full length in
  // *n. False when nothing complete came in time.
  bool receive(uint8_t* type, size_t* n, uint32_t timeout_ms) {
    if (!read_exact(type, 1, timeout_ms)) return false;
    size_t len = 0;
    for (int shift = 0, i = 0;; shift += 7, ++i) {
      uint8_t b;
      if (i == 4 || !read_exact(&b, 1, io_ms_)) return false;
      len |= size_t(b & 0x7F) << shift;
      if (!(b & 0x80)) break;
    }
    const size_t keep = len < VR_MQTT_BUFFER ? len : VR_MQTT_BUFFER;
    if (!read_exact(buf_, keep, io_ms_)) return false;
    for (size_t left = len - keep; left;) {   // too long for the buffer: drop the rest
      uint8_t sink[32];
      const size_t k = left < sizeof(sink) ? left : sizeof(sink);
      if (!read_exact(sink, k, io_ms_)) return false;
      left -= k;
    }
    *n = len;
    last_rx_ = millis();
    return true;
  }

  // Waits for PUBACK (type 4) or SUBACK (type 9) with this packet id; messages arriving meanwhile are handled.
  Err wait_ack(uint8_t want, uint16_t id, uint32_t timeout_ms) {
    const uint32_t t0 = millis();
    while (up_ && millis() - t0 < timeout_ms) {
      uint8_t type;
      size_t n;
      const uint32_t spent = millis() - t0;
      if (!receive(&type, &n, spent < timeout_ms ? timeout_ms - spent : 1)) break;
      if (type >> 4 == want && n >= 2 && ((buf_[0] << 8) | buf_[1]) == id) {
        if (want == 9 && (n < 3 || buf_[2] == 0x80)) return Err::Invalid;   // subscription refused
        return Err::Ok;
      }
      handle(type, n);
    }
    return up_ ? Err::Timeout : Err::Invalid;
  }

  void handle(uint8_t type, size_t n) {
    switch (type >> 4) {
      case 3: {   // PUBLISH
        const int qos = (type >> 1) & 3;
        if (n > VR_MQTT_BUFFER || n < 2) {
          log::warn("mqtt: message of %u bytes skipped (VR_MQTT_BUFFER %u)", unsigned(n), unsigned(VR_MQTT_BUFFER));
          return;
        }
        const size_t tlen = (size_t(buf_[0]) << 8) | buf_[1];
        size_t at = 2 + tlen + (qos ? 2 : 0);
        if (at > n) return;
        uint16_t id = qos ? uint16_t((buf_[2 + tlen] << 8) | buf_[3 + tlen]) : 0;
        char topic[128];
        const size_t tk = tlen < sizeof(topic) - 1 ? tlen : sizeof(topic) - 1;
        memcpy(topic, buf_ + 2, tk);
        topic[tk] = 0;
        if (handler_) handler_(topic, buf_ + at, n - at);
        if (handler_ctx_) handler_ctx_(topic, buf_ + at, n - at, ctx_);
        if (qos == 1) {   // PUBACK (after the handler: it may have used the buffer's data)
          Out o(buf_);
          o.u16(id);
          send(0x40, o.n);
        }
        break;
      }
      case 13:   // PINGRESP
        ping_out_ = false;
        break;
      default:   // PUBACK/SUBACK nobody waits for any more, UNSUBACK
        break;
    }
  }

  uint16_t next_id() {
    if (++id_ == 0) id_ = 1;
    return id_;
  }

  Err fail(Err e) {
    up_ = false;
    tcp_.close();
    return e;
  }

  Tcp tcp_;
  bool up_ = false, ping_out_ = false;
  uint32_t keep_ms_ = 0, io_ms_ = 5000, last_tx_ = 0, last_rx_ = 0;
  uint16_t id_ = 0;
  Handler handler_ = nullptr;
  HandlerCtx handler_ctx_ = nullptr;
  void* ctx_ = nullptr;
  uint8_t buf_[VR_MQTT_BUFFER];
};

}  // namespace verino::net
