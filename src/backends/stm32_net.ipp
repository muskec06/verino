// vr::net on STM32, nRF52840 and i.MX RT over a WIZnet W5500 (plan C-24, decision D-051), included by verino_net.h only. Apache-2.0.
//
// The W5500 runs TCP, UDP and IP in hardware with 8 sockets of 2 KB TX + 2 KB RX each; this file drives it
// over SPI (datasheet v1.1.0: frame = 16-bit address, control byte BSB[4:0] | RWB | OM, data) and adds what
// the chip leaves to the host: DHCP (RFC 2131, with renewal at half the lease), DNS (one A query) and SNTP.
// Header-only like the other optional parts, so a program without vr::net carries none of it.
//
// No background task: the link, the lease and the hourly SNTP query are looked after whenever a vr::net
// function runs (up(), Tcp, Udp). Wall-clock time reaches time() and gettimeofday() through the clock in
// stm32_common.cpp, nrf52.cpp and mcuxpresso.cpp (newlib's _gettimeofday).
#pragma once
#include <cstring>
#include <initializer_list>

#if !defined(VR_BACKEND_NRF52) && !defined(VR_BACKEND_MCUX) && !defined(VR_BACKEND_NUMICRO) && !defined(VR_BACKEND_SAMD21)
#include "vr_hal.h"
#endif

namespace verino::detail {
void set_wall_clock_ms(int64_t unix_ms);   // stm32_common.cpp
int64_t wall_clock_ms();                   // 0 until set
#if defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21)
uint32_t device_id(int word);              // 64 bits: FICR DEVICEID (nrf52.cpp), OCOTP CFG0 and CFG1 (mcuxpresso.cpp), UID (numicro.cpp)
#endif
}  // namespace verino::detail

namespace verino::net {
namespace detail_w5 {

// --- registers (datasheet section 4) ---
constexpr uint16_t MR = 0x0000, GAR = 0x0001, SUBR = 0x0005, SHAR = 0x0009, SIPR = 0x000F, RTR = 0x0019,
                   RCR = 0x001B, PHYCFGR = 0x002E, VERSIONR = 0x0039;
constexpr uint16_t Sn_MR = 0x00, Sn_CR = 0x01, Sn_IR = 0x02, Sn_SR = 0x03, Sn_PORT = 0x04, Sn_DIPR = 0x0C,
                   Sn_DPORT = 0x10, Sn_TX_FSR = 0x20, Sn_TX_WR = 0x24, Sn_RX_RSR = 0x26, Sn_RX_RD = 0x28;
constexpr uint8_t TCP = 0x01, UDP = 0x02;
constexpr uint8_t OPEN = 0x01, LISTEN = 0x02, CONNECT = 0x04, DISCON = 0x08, CLOSE = 0x10, SEND = 0x20, RECV = 0x40;
constexpr uint8_t S_CLOSED = 0x00, S_INIT = 0x13, S_LISTEN = 0x14, S_ESTABLISHED = 0x17, S_CLOSE_WAIT = 0x1C, S_UDP = 0x22;
constexpr uint8_t IR_CON = 0x01, IR_DISCON = 0x02, IR_TIMEOUT = 0x08, IR_SENDOK = 0x10;
constexpr const char* kLink = "ethernet (w5500)";

inline uint8_t reg_block(int s) { return uint8_t(1 + 4 * s); }
inline uint8_t tx_block(int s) { return uint8_t(2 + 4 * s); }
inline uint8_t rx_block(int s) { return uint8_t(3 + 4 * s); }

struct State {
  Spi* spi = nullptr;
  PinId cs = kNoPin;
  uint32_t hz = 0;
  bool started = false, link = false, up = false;
  bool chip = false;                   // it answers and has our settings
  uint8_t mac[6]{}, ip[4]{}, gw[4]{}, mask[4]{}, dns[4]{}, server[4]{};
  char ip_text[16] = "";
  uint32_t lease_s = 0, lease_at = 0, renew_retry_at = 0, link_checked = 0, bind_at = 0;
  bool used[8]{};
  uint16_t udp_port[8]{};              // of the open UDP sockets: opened again on a chip that lost its power
  uint16_t next_port = 0;
  ChangeCallback cb = nullptr;
  void* ctx = nullptr;
  char ntp_server[48] = "";
  uint32_t ntp_at = 0;
  uint8_t buf[600];   // one DHCP/DNS/SNTP message at a time
};
inline State g;

// --- SPI frames ---
inline void xfer_read(uint16_t addr, uint8_t bsb, uint8_t* r, size_t n) {
  const uint8_t h[3] = {uint8_t(addr >> 8), uint8_t(addr), uint8_t(bsb << 3)};
  g.spi->transfer(g.cs, g.hz, SpiMode0, h, 3, r, n);
}
inline void xfer_write(uint16_t addr, uint8_t bsb, const uint8_t* w, size_t n) {
  uint8_t f[3 + 128];
  while (n) {   // longer writes go as several frames; the address goes on with the data
    size_t k = n < 128 ? n : 128;
    f[0] = uint8_t(addr >> 8);
    f[1] = uint8_t(addr);
    f[2] = uint8_t((bsb << 3) | 0x04);
    memcpy(f + 3, w, k);
    g.spi->transfer(g.cs, g.hz, SpiMode0, f, 3 + k, nullptr, 0);
    addr = uint16_t(addr + k);
    w += k;
    n -= k;
  }
}
inline uint8_t r8(uint16_t a, uint8_t bsb) {
  uint8_t v = 0;
  xfer_read(a, bsb, &v, 1);
  return v;
}
inline void w8(uint16_t a, uint8_t bsb, uint8_t v) { xfer_write(a, bsb, &v, 1); }
inline uint16_t r16(uint16_t a, uint8_t bsb) {
  uint8_t b[2];
  xfer_read(a, bsb, b, 2);
  return uint16_t((b[0] << 8) | b[1]);
}
// Sn_TX_FSR and Sn_RX_RSR change while the chip works: read until two reads agree (datasheet 4.2).
inline uint16_t r16_stable(uint16_t a, uint8_t bsb) {
  uint16_t v = r16(a, bsb);
  for (int i = 0; i < 4; ++i) {
    uint16_t w = r16(a, bsb);
    if (w == v) break;
    v = w;
  }
  return v;
}
inline void w16(uint16_t a, uint8_t bsb, uint16_t v) {
  const uint8_t b[2] = {uint8_t(v >> 8), uint8_t(v)};
  xfer_write(a, bsb, b, 2);
}

// --- sockets ---
inline void command(int s, uint8_t c) {
  w8(Sn_CR, reg_block(s), c);
  for (uint32_t t = millis(); r8(Sn_CR, reg_block(s)) && millis() - t < 10;) {
  }
}
inline uint8_t status(int s) { return r8(Sn_SR, reg_block(s)); }
inline uint16_t ephemeral_port() {
  if (g.next_port < 49152) g.next_port = uint16_t(49152 + ((g.mac[4] << 8 | g.mac[5]) & 0x3FFF));
  uint16_t p = g.next_port;
  g.next_port = p == 65535 ? 49152 : uint16_t(p + 1);
  return p;
}
inline int open_socket(uint8_t proto, uint16_t port) {
  if (!g.chip) return -1;   // nobody there: no waiting for its status
  for (int s = 0; s < 8; ++s) {
    if (g.used[s]) continue;
    command(s, CLOSE);
    w8(Sn_MR, reg_block(s), proto);
    w16(Sn_PORT, reg_block(s), port ? port : ephemeral_port());
    w8(Sn_IR, reg_block(s), 0xFF);
    command(s, OPEN);
    const uint8_t want = proto == TCP ? S_INIT : S_UDP;
    for (uint32_t t = millis(); status(s) != want;) {
      if (millis() - t > 50) {
        command(s, CLOSE);
        return -1;
      }
    }
    g.used[s] = true;
    g.udp_port[s] = proto == UDP ? r16(Sn_PORT, reg_block(s)) : 0;
    return s;
  }
  return -1;
}
inline void free_socket(int s) {
  if (s < 0 || s > 7) return;
  command(s, CLOSE);
  g.used[s] = false;
  g.udp_port[s] = 0;
}
inline void set_dest(int s, const uint8_t ip[4], uint16_t port) {
  xfer_write(Sn_DIPR, reg_block(s), ip, 4);
  w16(Sn_DPORT, reg_block(s), port);
}
// Puts data in the TX buffer and sends it, in pieces when it is larger than the free space. Returns the bytes
// the chip took; fewer when the connection broke or did not take data within timeout_ms.
inline size_t send_data(int s, const uint8_t* d, size_t n, uint32_t timeout_ms) {
  size_t done = 0;
  const uint32_t t0 = millis();
  while (done < n) {
    uint16_t free = r16_stable(Sn_TX_FSR, reg_block(s));
    if (!free) {
      const uint8_t st = status(s);
      if ((st != S_ESTABLISHED && st != S_CLOSE_WAIT && st != S_UDP) || millis() - t0 > timeout_ms) break;
      delay_ms(1);
      continue;
    }
    size_t k = n - done < free ? n - done : free;
    const uint16_t wr = r16(Sn_TX_WR, reg_block(s));
    xfer_write(wr, tx_block(s), d + done, k);
    w16(Sn_TX_WR, reg_block(s), uint16_t(wr + k));
    command(s, SEND);
    for (;;) {   // SENDOK, or TIMEOUT / DISCON: the data did not go
      const uint8_t ir = r8(Sn_IR, reg_block(s));
      if (ir & IR_SENDOK) {
        w8(Sn_IR, reg_block(s), IR_SENDOK);
        break;
      }
      if ((ir & (IR_TIMEOUT | IR_DISCON)) || status(s) == S_CLOSED || millis() - t0 > timeout_ms) return done;
    }
    done += k;
  }
  return done;
}
inline uint16_t rx_size(int s) { return r16_stable(Sn_RX_RSR, reg_block(s)); }
// Takes n bytes from the RX buffer (skips them when r is null) and gives the space back.
inline void take_rx(int s, uint8_t* r, uint16_t n) {
  const uint16_t rd = r16(Sn_RX_RD, reg_block(s));
  if (r && n) xfer_read(rd, rx_block(s), r, n);
  w16(Sn_RX_RD, reg_block(s), uint16_t(rd + n));
  command(s, RECV);
}
// The next datagram into buf (cut to n); its length (before the cut), or -1 when none came in time.
inline int udp_receive(int s, uint8_t* buf, size_t n, uint32_t timeout_ms, uint8_t from[4], uint16_t* from_port) {
  const uint32_t t0 = millis();
  while (rx_size(s) < 8) {
    if (millis() - t0 >= timeout_ms) return -1;
    delay_ms(1);
  }
  uint8_t h[8];
  take_rx(s, h, 8);   // the part's header: source IP, source port, length
  const uint16_t len = uint16_t((h[6] << 8) | h[7]);
  const uint16_t keep = len < n ? len : uint16_t(n);
  if (keep) take_rx(s, buf, keep);
  if (len > keep) take_rx(s, nullptr, uint16_t(len - keep));
  if (from) memcpy(from, h, 4);
  if (from_port) *from_port = uint16_t((h[4] << 8) | h[5]);
  return len;
}

// --- helpers ---
inline bool parse_ip(const char* t, uint8_t ip[4]) {
  for (int i = 0; i < 4; ++i) {
    if (*t < '0' || *t > '9') return false;
    unsigned v = 0;
    for (int d = 0; *t >= '0' && *t <= '9'; ++d, ++t) {
      if (d == 3) return false;
      v = v * 10 + unsigned(*t - '0');
    }
    if (v > 255 || (i < 3 && *t++ != '.')) return false;
    ip[i] = uint8_t(v);
  }
  return *t == 0;
}
inline void ip_text(const uint8_t ip[4], char* out) {
  format(out, 16, "%u.%u.%u.%u", unsigned(ip[0]), unsigned(ip[1]), unsigned(ip[2]), unsigned(ip[3]));
}
inline uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

inline void set_up(bool up) {
  if (g.up == up) return;
  g.up = up;
  if (g.cb) g.cb(up, g.ctx);
}

// --- DHCP (RFC 2131) ---
constexpr uint8_t DISCOVER = 1, OFFER = 2, REQUEST = 3, ACK = 5, NAK = 6;

inline size_t dhcp_message(uint8_t type, uint32_t xid, const uint8_t* ciaddr, const uint8_t* want,
                           const uint8_t* server) {
  uint8_t* p = g.buf;
  memset(p, 0, 240);
  p[0] = 1, p[1] = 1, p[2] = 6;
  p[4] = uint8_t(xid >> 24), p[5] = uint8_t(xid >> 16), p[6] = uint8_t(xid >> 8), p[7] = uint8_t(xid);
  if (ciaddr) memcpy(p + 12, ciaddr, 4);
  else p[10] = 0x80;   // no address yet: ask for broadcast answers
  memcpy(p + 28, g.mac, 6);
  p[236] = 0x63, p[237] = 0x82, p[238] = 0x53, p[239] = 0x63;
  size_t i = 240;
  p[i++] = 53, p[i++] = 1, p[i++] = type;
  p[i++] = 61, p[i++] = 7, p[i++] = 1;   // client identifier: hardware type + MAC
  memcpy(p + i, g.mac, 6), i += 6;
  if (want) p[i++] = 50, p[i++] = 4, memcpy(p + i, want, 4), i += 4;
  if (server) p[i++] = 54, p[i++] = 4, memcpy(p + i, server, 4), i += 4;
  p[i++] = 55, p[i++] = 4, p[i++] = 1, p[i++] = 3, p[i++] = 6, p[i++] = 51;   // mask, router, DNS, lease
  p[i++] = 255;
  return i;
}

struct Offer {
  uint8_t type = 0, ip[4]{}, server[4]{}, mask[4]{}, gw[4]{}, dns[4]{};
  uint32_t lease_s = 0;
};

inline bool dhcp_parse(const uint8_t* p, int len, uint32_t xid, Offer* o) {
  if (len < 240 || p[0] != 2 || be32(p + 4) != xid || memcmp(p + 28, g.mac, 6) != 0 || be32(p + 236) != 0x63825363)
    return false;
  memcpy(o->ip, p + 16, 4);
  for (int i = 240; i < len && p[i] != 255;) {
    if (p[i] == 0) {
      ++i;
      continue;
    }
    if (i + 1 >= len || i + 2 + p[i + 1] > len) break;
    const uint8_t code = p[i], n = p[i + 1];
    const uint8_t* v = p + i + 2;
    if (code == 53 && n >= 1) o->type = v[0];
    if (code == 54 && n >= 4) memcpy(o->server, v, 4);
    if (code == 1 && n >= 4) memcpy(o->mask, v, 4);
    if (code == 3 && n >= 4) memcpy(o->gw, v, 4);
    if (code == 6 && n >= 4) memcpy(o->dns, v, 4);
    if (code == 51 && n >= 4) o->lease_s = be32(v);
    i += 2 + n;
  }
  return o->type != 0;
}

// One exchange: send, wait for an answer of one of the wanted types, resend every 2 s until timeout_ms.
inline bool dhcp_exchange(int s, const uint8_t* to, size_t len, uint32_t xid, uint8_t want1, uint8_t want2,
                          uint32_t timeout_ms, Offer* o) {
  uint8_t msg[300];
  memcpy(msg, g.buf, len);
  const uint32_t t0 = millis();
  while (millis() - t0 < timeout_ms) {
    set_dest(s, to, 67);
    send_data(s, msg, len, 500);
    const uint32_t ts = millis();
    while (millis() - ts < 2000 && millis() - t0 < timeout_ms) {
      int n = udp_receive(s, g.buf, sizeof(g.buf), 50, nullptr, nullptr);
      if (n < 0) continue;
      if (n > int(sizeof(g.buf))) n = sizeof(g.buf);
      *o = Offer{};
      if (dhcp_parse(g.buf, n, xid, o) && (o->type == want1 || o->type == want2)) return true;
    }
  }
  return false;
}

inline void apply_lease(const Offer& o) {
  memcpy(g.ip, o.ip, 4), memcpy(g.mask, o.mask, 4), memcpy(g.gw, o.gw, 4), memcpy(g.dns, o.dns, 4);
  memcpy(g.server, o.server, 4);
  xfer_write(SIPR, 0, g.ip, 4);
  xfer_write(SUBR, 0, g.mask, 4);
  xfer_write(GAR, 0, g.gw, 4);
  ip_text(g.ip, g.ip_text);
  g.lease_s = o.lease_s ? o.lease_s : 3600;
  g.lease_at = g.renew_retry_at = millis();
}

inline uint32_t new_xid() { return (uint32_t(g.mac[2]) << 24 | uint32_t(g.mac[3]) << 16) ^ millis() ^ 0x5654u; }

inline bool dhcp_bind(uint32_t timeout_ms) {
  const int s = open_socket(UDP, 68);
  if (s < 0) return false;
  static const uint8_t kBroadcast[4] = {255, 255, 255, 255};
  const uint32_t t0 = millis();
  bool ok = false;
  while (!ok && millis() - t0 < timeout_ms) {
    const uint32_t xid = new_xid();
    Offer o;
    size_t len = dhcp_message(DISCOVER, xid, nullptr, nullptr, nullptr);
    if (!dhcp_exchange(s, kBroadcast, len, xid, OFFER, OFFER, timeout_ms - (millis() - t0), &o)) break;
    const Offer offer = o;
    len = dhcp_message(REQUEST, xid, nullptr, offer.ip, offer.server);
    const uint32_t left = timeout_ms - (millis() - t0);
    if (!dhcp_exchange(s, kBroadcast, len, xid, ACK, NAK, left < 3000 ? left : 3000, &o)) continue;
    if (o.type == ACK) {
      if (!o.lease_s) o.lease_s = offer.lease_s;
      apply_lease(o);
      ok = true;
    }
  }
  free_socket(s);
  return ok;
}

// Renewal at half the lease, and at the latest after 20 days (a 32-bit millis() cannot tell more than 49): REQUEST to the server that gave it. Failing that, a retry every minute; when
// the lease runs out the address is dropped and DHCP starts again.
inline void dhcp_renew() {
  constexpr uint32_t kRenewMax = 20u * 86400u;
  const uint32_t age_s = (millis() - g.lease_at) / 1000;
  if (!g.lease_s || age_s < (g.lease_s / 2 < kRenewMax ? g.lease_s / 2 : kRenewMax) || int32_t(millis() - g.renew_retry_at) < 0) return;
  bool ok = false;
  const int s = open_socket(UDP, 68);
  if (s >= 0) {
    const uint32_t xid = new_xid();
    Offer o;
    const size_t len = dhcp_message(REQUEST, xid, g.ip, nullptr, nullptr);
    if (dhcp_exchange(s, g.server, len, xid, ACK, NAK, 1500, &o) && o.type == ACK) {
      if (!o.mask[0]) memcpy(o.mask, g.mask, 4);
      if (!o.gw[0]) memcpy(o.gw, g.gw, 4);
      if (!o.dns[0]) memcpy(o.dns, g.dns, 4);
      if (!o.server[0]) memcpy(o.server, g.server, 4);
      apply_lease(o);
      ok = true;
    }
    free_socket(s);
  }
  if (ok) return;
  g.renew_retry_at = millis() + 60000;
  if (age_s >= g.lease_s) {
    log::warn("net: DHCP lease of %s ran out", g.ip_text);
    memset(g.ip, 0, 4);
    xfer_write(SIPR, 0, g.ip, 4);
    g.ip_text[0] = 0;
    set_up(false);
    if (dhcp_bind(3000)) {
      log::info("net: up %s on %s", g.ip_text, kLink);
      set_up(g.link);
    }
  }
}

// --- DNS (RFC 1035): one A query ---
inline Err dns_query(const char* name, uint8_t out[4], uint32_t timeout_ms) {
  uint8_t* p = g.buf;
  const uint16_t id = uint16_t(millis() ^ 0xA5C3);
  size_t i = 0;
  p[i++] = uint8_t(id >> 8), p[i++] = uint8_t(id), p[i++] = 0x01, p[i++] = 0x00;   // recursion desired
  p[i++] = 0, p[i++] = 1, p[i++] = 0, p[i++] = 0, p[i++] = 0, p[i++] = 0, p[i++] = 0, p[i++] = 0;
  for (const char* label = name; *label;) {
    const char* dot = strchr(label, '.');
    const size_t n = dot ? size_t(dot - label) : strlen(label);
    if (n == 0 || n > 63 || i + n + 6 > 300) return Err::Invalid;
    p[i++] = uint8_t(n);
    memcpy(p + i, label, n), i += n;
    label += n + (dot ? 1 : 0);
  }
  p[i++] = 0, p[i++] = 0, p[i++] = 1, p[i++] = 0, p[i++] = 1;   // QTYPE A, QCLASS IN
  const int s = open_socket(UDP, 0);
  if (s < 0) return Err::Busy;
  set_dest(s, g.dns, 53);
  Err e = Err::Timeout;
  uint8_t q[300];
  memcpy(q, p, i);
  const uint32_t t0 = millis();
  for (int attempt = 0; attempt < 3 && e == Err::Timeout && millis() - t0 < timeout_ms; ++attempt) {
    send_data(s, q, i, 500);
    const uint32_t ts = millis();
    while (millis() - ts < timeout_ms / 3 + 1) {
      int n = udp_receive(s, p, sizeof(g.buf), 50, nullptr, nullptr);
      if (n < 12) continue;
      if (n > int(sizeof(g.buf))) n = sizeof(g.buf);
      if (p[0] != uint8_t(id >> 8) || p[1] != uint8_t(id) || !(p[2] & 0x80)) continue;
      if ((p[3] & 0x0F) != 0) {
        e = Err::Invalid;   // NXDOMAIN and other refusals
        break;
      }
      int k = 12;
      for (int qd = (p[4] << 8) | p[5]; qd > 0 && k < n; --qd) {   // skip the question(s)
        while (k < n && p[k] && !(p[k] & 0xC0)) k += p[k] + 1;
        k += (k < n && (p[k] & 0xC0)) ? 2 : 1;
        k += 4;
      }
      for (int an = (p[6] << 8) | p[7]; an > 0 && k + 10 <= n; --an) {
        while (k < n && p[k] && !(p[k] & 0xC0)) k += p[k] + 1;
        k += (k < n && (p[k] & 0xC0)) ? 2 : 1;
        if (k + 10 > n) break;
        const int type = (p[k] << 8) | p[k + 1], rdlen = (p[k + 8] << 8) | p[k + 9];
        k += 10;
        if (type == 1 && rdlen == 4 && k + 4 <= n) {
          memcpy(out, p + k, 4);
          e = Err::Ok;
          break;
        }
        k += rdlen;
      }
      if (e != Err::Ok) e = Err::Invalid;   // an answer without an A record
      break;
    }
  }
  free_socket(s);
  return e;
}

inline Err resolve4(const char* host, uint8_t out[4], uint32_t timeout_ms) {
  if (!host || !*host) return Err::Invalid;
  if (parse_ip(host, out)) return Err::Ok;
  return dns_query(host, out, timeout_ms);
}

// --- SNTP (RFC 4330) ---
constexpr uint32_t kNtpEpoch = 2208988800u;   // 1900-01-01 to 1970-01-01

inline Err sntp_query(const char* server, uint32_t timeout_ms) {
  uint8_t addr[4];
  if (Err e = resolve4(server, addr, timeout_ms); e != Err::Ok) return e;
  const int s = open_socket(UDP, 0);
  if (s < 0) return Err::Busy;
  set_dest(s, addr, 123);
  uint8_t req[48] = {0x23};   // LI 0, version 4, mode 3 (client)
  Err e = Err::Timeout;
  const uint32_t t0 = millis();
  while (e == Err::Timeout && millis() - t0 < timeout_ms) {
    send_data(s, req, sizeof(req), 500);
    const uint32_t sent = millis();
    while (millis() - sent < 1000 && millis() - t0 < timeout_ms) {
      const int n = udp_receive(s, g.buf, sizeof(g.buf), 50, nullptr, nullptr);
      if (n < 48 || (g.buf[0] & 7) != 4) continue;   // server mode only
      const uint32_t secs = be32(g.buf + 40), frac = be32(g.buf + 44);
      if (secs < kNtpEpoch) continue;
      const uint32_t rtt = millis() - sent;
      const int64_t ms = int64_t(secs - kNtpEpoch) * 1000 + int64_t((uint64_t(frac) * 1000) >> 32) + rtt / 2;
      verino::detail::set_wall_clock_ms(ms);
      g.ntp_at = millis();
      e = Err::Ok;
      break;
    }
  }
  free_socket(s);
  return e;
}

// Everything that would run in a network task elsewhere: link changes, lease renewal, hourly SNTP.
constexpr uint8_t kRetries = 4;   // RCR, 8 after a reset and FFh with nobody on the bus: tells whether the chip has our settings

inline void chip_setup() {
  w8(MR, 0, 0x80);   // software reset
  for (uint32_t t = millis(); (r8(MR, 0) & 0x80) && millis() - t < 10;) {
  }
  xfer_write(SHAR, 0, g.mac, 6);
  w16(RTR, 0, 2000);   // 200 ms per retry, 4 retries: a dead peer shows in about 1 s
  w8(RCR, 0, kRetries);
  g.chip = true;
}

// A chip that does not answer any more (its cable), or that lost its power and with it address, sockets and settings. TCP connections are
// gone, a listener listens again at its next accept(), and UDP sockets are opened again here. False while there is no chip.
inline bool chip_ok() {
  if (r8(RCR, 0) == kRetries || r8(RCR, 0) == kRetries) return true;   // twice: one disturbed read is no reason to start again
  if (g.chip) log::error("net: the W5500 does not answer or lost its power");
  g.chip = g.link = false;
  memset(g.ip, 0, 4);
  g.ip_text[0] = 0;
  g.lease_s = 0;
  set_up(false);
  if (r8(VERSIONR, 0) != 0x04 || r8(VERSIONR, 0) != 0x04) return false;
  chip_setup();
  g.bind_at = millis();
  for (int s = 0; s < 8; ++s) {
    if (!g.udp_port[s]) continue;
    w8(Sn_MR, reg_block(s), UDP);
    w16(Sn_PORT, reg_block(s), g.udp_port[s]);
    command(s, OPEN);
  }
  return true;
}

inline void poll() {
  if (!g.started) return;
  const uint32_t now = millis();
  if (now - g.link_checked < 20) return;
  g.link_checked = now;
  if (!chip_ok()) return;
  const bool link = r8(PHYCFGR, 0) & 0x01;
  if (link != g.link) {
    g.link = link;
    log::info(link ? "net: link up" : "net: link down");
    set_up(link && g.ip_text[0]);
    g.bind_at = now;
  }
  if (g.link && !g.ip_text[0] && int32_t(now - g.bind_at) >= 0) {   // begin() found no cable or no DHCP server, or the chip started again
    if (dhcp_bind(2000)) {
      log::info("net: up %s on %s", g.ip_text, kLink);
      set_up(true);
    } else {
      g.bind_at = millis() + 10000;
    }
  }
  if (!g.up) return;
  dhcp_renew();
  if (g.ntp_server[0] && millis() - g.ntp_at > 3600000u) {
    if (sntp_query(g.ntp_server, 1000) != Err::Ok) g.ntp_at += 60000 - 3600000u;   // again in a minute
  }
}

}  // namespace detail_w5

inline Err begin(const W5500& eth, uint32_t timeout_ms) {
  using namespace detail_w5;
  if (g.started) return Err::Busy;
  g.spi = &eth.spi, g.cs = eth.cs, g.hz = eth.hz;
  if (eth.reset != kNoPin) {   // RSTn low for at least 500 us, then 1 ms for the PLL (datasheet 5.5.1)
    static Pin rst(eth.reset, Output);
    rst.begin();
    rst.low();
    delay_ms(1);
    rst.high();
    delay_ms(2);
  }
  const uint8_t version = r8(VERSIONR, 0);
  if (version != 0x04) {
    log::error("net: no W5500 on the bus (version 0x%02x, want 0x04)", unsigned(version));
    return Err::Invalid;
  }
  // MAC: locally administered (02h), the rest a hash of the chip's unique ID (STM32: 96 bits, nRF52840 and i.MX RT: 64).
  uint32_t h = 2166136261u;
#if defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21)
  for (uint32_t w : {verino::detail::device_id(0), verino::detail::device_id(1)}) {
#else
  for (uint32_t w : {HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2()}) {
#endif
    for (int i = 0; i < 4; ++i) h = (h ^ ((w >> (8 * i)) & 0xFF)) * 16777619u;
  }
  g.mac[0] = 0x02, g.mac[1] = 0x00;
  g.mac[2] = uint8_t(h >> 24), g.mac[3] = uint8_t(h >> 16), g.mac[4] = uint8_t(h >> 8), g.mac[5] = uint8_t(h);
  chip_setup();
  g.started = true;
  const uint32_t t0 = millis();
  while (!(r8(PHYCFGR, 0) & 0x01)) {
    if (millis() - t0 >= timeout_ms) {
      log::error("net: no Ethernet link after %u ms (cable? still trying)", unsigned(timeout_ms));
      return Err::Timeout;
    }
    delay_ms(10);
  }
  g.link = true;
  g.link_checked = millis();
  if (!dhcp_bind(timeout_ms - (millis() - t0))) {
    log::error("net: no DHCP answer after %u ms on %s (still trying)", unsigned(timeout_ms), kLink);
    g.bind_at = millis() + 10000;
    return Err::Timeout;
  }
  log::info("net: up %s on %s", g.ip_text, kLink);
  set_up(true);
  return Err::Ok;
}

inline bool up() {
  detail_w5::poll();
  return detail_w5::g.up;
}
inline const char* ip() { return detail_w5::g.up ? detail_w5::g.ip_text : ""; }
inline const char* link() { return detail_w5::kLink; }
inline void on_change(ChangeCallback cb, void* ctx) {
  detail_w5::g.cb = cb;
  detail_w5::g.ctx = ctx;
}

inline Err sync_time(const char* server, uint32_t timeout_ms) {
  if (!up()) return Err::Invalid;
  if (!server || !*server || strlen(server) >= sizeof(detail_w5::g.ntp_server)) return Err::Invalid;
  strcpy(detail_w5::g.ntp_server, server);
  const Err e = detail_w5::sntp_query(server, timeout_ms);
  if (e == Err::Ok) {
    log::info("net: time %lld from %s", static_cast<long long>(unix_time()), server);
  } else {
    log::warn("net: no SNTP answer from %s after %u ms", server, unsigned(timeout_ms));
  }
  return e;
}
inline bool time_synced() { return verino::detail::wall_clock_ms() != 0; }
inline int64_t unix_time() { return verino::detail::wall_clock_ms() / 1000; }

inline Err resolve(const char* host, char* ip, size_t n, uint32_t timeout_ms) {
  if (!ip || n < 16 || !up()) return Err::Invalid;
  uint8_t a[4];
  const Err e = detail_w5::resolve4(host, a, timeout_ms);
  if (e == Err::Ok) detail_w5::ip_text(a, ip);
  return e;
}

// --- Tcp ---
inline Err Tcp::connect(const char* host, uint16_t port, uint32_t timeout_ms) {
  using namespace detail_w5;
  if (h_ >= 0) return Err::Busy;
  if (!up()) return Err::Invalid;
  uint8_t addr[4];
  if (Err e = resolve4(host, addr, timeout_ms); e != Err::Ok) return e;
  const int s = open_socket(TCP, 0);
  if (s < 0) return Err::Busy;
  set_dest(s, addr, port);
  command(s, CONNECT);
  for (uint32_t t0 = millis();;) {
    const uint8_t st = status(s);
    if (st == S_ESTABLISHED) {
      w8(Sn_IR, reg_block(s), IR_CON);
      h_ = s;
      return Err::Ok;
    }
    if (st == S_CLOSED || (r8(Sn_IR, reg_block(s)) & IR_TIMEOUT) || millis() - t0 >= timeout_ms) break;
    delay_ms(1);
  }
  free_socket(s);
  return Err::Timeout;
}
inline size_t Tcp::write(const void* data, size_t n) {
  if (h_ < 0) return 0;
  detail_w5::poll();
  const size_t sent = detail_w5::send_data(h_, static_cast<const uint8_t*>(data), n, 5000);
  if (sent < n) close();
  return sent;
}
inline size_t Tcp::write(const char* text) { return write(text, strlen(text)); }
inline size_t Tcp::available() {
  if (h_ < 0) return 0;
  detail_w5::poll();
  return detail_w5::rx_size(h_);
}
inline size_t Tcp::read(void* buf, size_t n, uint32_t timeout_ms) {
  if (h_ < 0 || !n) return 0;
  const uint32_t t0 = millis();
  uint16_t have;
  while (!(have = detail_w5::rx_size(h_))) {
    const uint8_t st = detail_w5::status(h_);
    if ((st != detail_w5::S_ESTABLISHED) || millis() - t0 >= timeout_ms) return 0;
    delay_ms(1);
  }
  const uint16_t k = have < n ? have : uint16_t(n);
  detail_w5::take_rx(h_, static_cast<uint8_t*>(buf), k);
  return k;
}
inline bool Tcp::connected() {
  if (h_ < 0) return false;
  detail_w5::poll();
  const uint8_t st = detail_w5::status(h_);
  return st == detail_w5::S_ESTABLISHED || (st == detail_w5::S_CLOSE_WAIT && detail_w5::rx_size(h_) > 0);
}
inline void Tcp::close() {
  using namespace detail_w5;
  if (h_ < 0) return;
  const uint8_t st = status(h_);
  if (st == S_ESTABLISHED || st == S_CLOSE_WAIT) {   // FIN first, then let the socket go
    command(h_, DISCON);
    for (uint32_t t = millis(); status(h_) != S_CLOSED && millis() - t < 100;) delay_ms(1);
  }
  free_socket(h_);
  h_ = -1;
}

// --- Udp ---
inline Err Udp::begin(uint16_t local_port) {
  if (h_ >= 0) return Err::Busy;
  if (!up()) return Err::Invalid;
  h_ = detail_w5::open_socket(detail_w5::UDP, local_port);
  return h_ >= 0 ? Err::Ok : Err::Busy;
}
inline Err Udp::send(const char* host, uint16_t port, const void* data, size_t n) {
  if (h_ < 0 || !up()) return Err::Invalid;
  uint8_t addr[4];
  if (Err e = detail_w5::resolve4(host, addr, 5000); e != Err::Ok) return e;
  detail_w5::set_dest(h_, addr, port);
  return detail_w5::send_data(h_, static_cast<const uint8_t*>(data), n, 1000) == n ? Err::Ok : Err::Timeout;
}
inline size_t Udp::receive(void* buf, size_t n, uint32_t timeout_ms, char* from_ip, uint16_t* from_port) {
  if (h_ < 0) return 0;
  detail_w5::poll();
  uint8_t from[4];
  const int len = detail_w5::udp_receive(h_, static_cast<uint8_t*>(buf), n, timeout_ms, from, from_port);
  if (len < 0) return 0;
  if (from_ip) detail_w5::ip_text(from, from_ip);
  return size_t(len) < n ? size_t(len) : n;
}
inline void Udp::close() {
  if (h_ < 0) return;
  detail_w5::free_socket(h_);
  h_ = -1;
}


// --- TcpServer: a hardware socket in LISTEN becomes the connection; the next free socket then listens ---
namespace detail_w5 {
inline int listen_socket(uint16_t port) {
  const int s = open_socket(TCP, port);
  if (s < 0) return -1;
  command(s, LISTEN);
  // A connection can come in between LISTEN and this read (the simulator's W5500 takes a waiting one at
  // once): ESTABLISHED is a good listener too, accept() hands it over. Anything else failed.
  const uint8_t st = status(s);
  if (st != S_LISTEN && st != S_ESTABLISHED) {
    free_socket(s);
    return -1;
  }
  return s;
}
}  // namespace detail_w5
inline Err TcpServer::begin(uint16_t port) {
  if (h_ >= 0) return Err::Busy;
  if (!up()) return Err::Invalid;
  h_ = detail_w5::listen_socket(port);
  if (h_ < 0) return Err::Busy;
  port_ = port;
  return Err::Ok;
}
inline Err TcpServer::accept(Tcp& client, uint32_t timeout_ms) {
  using namespace detail_w5;
  if (!port_) return Err::Invalid;
  if (client.h_ >= 0) return Err::Busy;
  for (uint32_t t0 = millis();;) {
    poll();
    if (g.chip && h_ < 0) h_ = listen_socket(port_);   // a socket freed since the last connection took the listener
    if (g.chip && h_ >= 0) {
      const uint8_t st = status(h_);
      if (st == S_ESTABLISHED || (st == S_CLOSE_WAIT && rx_size(h_) > 0)) {
        w8(Sn_IR, reg_block(h_), IR_CON);
        client.h_ = h_;
        h_ = listen_socket(port_);   // -1 when all 8 sockets are busy: tried again on the next accept()
        return Err::Ok;
      }
      if (st != S_LISTEN) {   // the peer left before it was taken: listen again
        free_socket(h_);
        h_ = listen_socket(port_);
      }
    }
    if (millis() - t0 >= timeout_ms) return Err::Timeout;
    delay_ms(1);
  }
}
inline void TcpServer::close() {
  detail_w5::free_socket(h_);
  h_ = -1;
  port_ = 0;
}

}  // namespace verino::net
