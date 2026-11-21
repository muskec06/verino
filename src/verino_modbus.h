// Verino RS-485 and Modbus RTU (opt-in: #include <verino_modbus.h>). Apache-2.0.
//
//   vr::Uart uart{pins::RS485, 9600};
//   vr::Rs485 bus{uart, pins::RS485_DE};            // transceiver's DE (and /RE) pin: high while sending
//   vr::modbus::Master mb{bus};
//   uint16_t v[2];
//   if (mb.read_holding(1, 0x0000, 2, v) == vr::Err::Ok) ...   // unit 1, registers 0 and 1
//   mb.write_register(1, 0x0010, 1234);
//   mb.write_coil(1, 3, true);
//   if (e == vr::Err::Nack) vr::log::warn("exception %u", mb.exception());   // the device refused (code 1..11)
//
//   uint16_t regs[8]; vr::modbus::Slave dev{bus, 7};   // this board as unit 7
//   dev.holding(regs, 8);                              // registers 0..7 read and written by the master
//   for (;;) { dev.poll(); ... }                       // answers requests as they come
//
// Frames are found by their length (function code, byte counts), not by the 3.5-character silence, so they
// survive emulators and USB adapters that bunch bytes; the silence is still kept before each request the
// master sends; inside an answer the master accepts gaps up to its byte timeout (50 ms), and a slave drops a
// half frame after 50 ms of silence. Errors: Err::Timeout no answer, Err::Nack an
// exception answer (exception() has the code), Err::Invalid a bad answer (CRC, unit, length) or bad arguments.
// Unit 0 is a broadcast (writes only, no answer). Function codes: 1, 2, 3, 4, 5, 6, 15, 16.
// No heap; one request at a time per object; not for interrupt context. Header-only and portable: it uses
// only vr::Uart and vr::Pin, so it runs on every Verino target and on native (tests).
#pragma once
#include "verino.h"

namespace verino {

// Half-duplex RS-485: DE is driven high for the length of each write (until the last stop bit is out).
// Transceivers with automatic direction need no DE pin: use the vr::Uart directly instead.
class Rs485 {
 public:
  Rs485(Uart& uart, PinId de) : uart_(uart), de_(de, Output) {}
  Rs485(const Rs485&) = delete;
  Rs485& operator=(const Rs485&) = delete;
  size_t write(const uint8_t* data, size_t n) {
    de_.high();
    size_t k = uart_.write(data, n);
    uart_.flush(uint32_t(n * 11000u / (uart_.baud() ? uart_.baud() : 1)) + 20);   // last stop bit out: DE low
    de_.low();
    return k;
  }
  size_t available() { return uart_.available(); }
  size_t read(uint8_t* buf, size_t n, uint32_t timeout_ms = 0) { return uart_.read(buf, n, timeout_ms); }
  Uart& uart() { return uart_; }
  Pin& de() { return de_; }
 private:
  Uart& uart_;
  Pin de_;
};

namespace modbus {

enum : uint8_t {
  ReadCoils = 1, ReadDiscrete = 2, ReadHolding = 3, ReadInput = 4,
  WriteCoil = 5, WriteRegister = 6, WriteCoils = 15, WriteRegisters = 16,
};
enum : uint8_t { IllegalFunction = 1, IllegalAddress = 2, IllegalValue = 3, DeviceFailure = 4 };   // exceptions

constexpr size_t kMaxFrame = 256;

inline uint16_t crc16(const uint8_t* d, size_t n) {
  uint16_t c = 0xFFFF;
  for (size_t i = 0; i < n; ++i) {
    c ^= d[i];
    for (int b = 0; b < 8; ++b) c = (c & 1) ? uint16_t((c >> 1) ^ 0xA001) : uint16_t(c >> 1);
  }
  return c;
}

namespace detail {
inline void put16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }
inline uint16_t get16(const uint8_t* p) { return uint16_t((p[0] << 8) | p[1]); }
inline void seal(uint8_t* f, size_t n) {   // CRC after n bytes, low byte first
  uint16_t c = crc16(f, n);
  f[n] = uint8_t(c);
  f[n + 1] = uint8_t(c >> 8);
}
inline bool sealed(const uint8_t* f, size_t n) {   // n includes the CRC
  return n >= 4 && crc16(f, n - 2) == uint16_t(f[n - 2] | (f[n - 1] << 8));
}
// The port: a plain Uart, or an Rs485 for its DE pin.
struct Port {
  Uart* uart;
  Rs485* rs485;
  size_t write(const uint8_t* d, size_t n) {
    if (rs485) return rs485->write(d, n);
    size_t k = uart->write(d, n);
    uart->flush(uint32_t(n * 11000u / (uart->baud() ? uart->baud() : 1)) + 20);
    return k;
  }
};
// 3.5 characters of 11 bits at the given baud, at least 1.75 ms (the standard's floor above 19200 baud).
inline uint32_t gap_us(uint32_t baud) {
  uint32_t us = baud ? uint32_t(38500000u / baud) : 1750u;
  return us < 1750u ? 1750u : us;
}
}  // namespace detail

class Master {
 public:
  explicit Master(Uart& uart) : port_{&uart, nullptr}, gap_(detail::gap_us(uart.baud())) {}
  explicit Master(Rs485& bus) : port_{&bus.uart(), &bus}, gap_(detail::gap_us(bus.uart().baud())) {}
  Master(const Master&) = delete;
  Master& operator=(const Master&) = delete;

  void set_timeout(uint32_t ms) { timeout_ = ms; }   // wait for the first byte of an answer (default 200 ms)
  // Longest silence inside an answer (default 50 ms). The standard allows 1.5 characters, but USB adapters,
  // radio links and emulators deliver bytes in bunches; a longer wait only delays the report of a broken answer.
  void set_byte_timeout(uint32_t ms) { byte_timeout_ = ms; }
  uint8_t exception() const { return exception_; }   // code of the last Err::Nack, else 0

  Err read_holding(uint8_t unit, uint16_t addr, uint16_t count, uint16_t* out) {
    return read_regs(ReadHolding, unit, addr, count, out);
  }
  Err read_input(uint8_t unit, uint16_t addr, uint16_t count, uint16_t* out) {
    return read_regs(ReadInput, unit, addr, count, out);
  }
  // Bits packed as in the frame: coil addr in bit 0 of out[0], addr + 8 in bit 0 of out[1], ...
  Err read_coils(uint8_t unit, uint16_t addr, uint16_t count, uint8_t* out) {
    return read_bits(ReadCoils, unit, addr, count, out);
  }
  Err read_discrete(uint8_t unit, uint16_t addr, uint16_t count, uint8_t* out) {
    return read_bits(ReadDiscrete, unit, addr, count, out);
  }
  Err write_register(uint8_t unit, uint16_t addr, uint16_t value) {
    uint8_t f[8] = {unit, WriteRegister};
    detail::put16(f + 2, addr);
    detail::put16(f + 4, value);
    return single(f);
  }
  Err write_coil(uint8_t unit, uint16_t addr, bool on) {
    uint8_t f[8] = {unit, WriteCoil};
    detail::put16(f + 2, addr);
    detail::put16(f + 4, on ? 0xFF00 : 0x0000);
    return single(f);
  }
  Err write_registers(uint8_t unit, uint16_t addr, uint16_t count, const uint16_t* values) {
    if (count == 0 || count > 123) return Err::Invalid;
    uint8_t f[kMaxFrame] = {unit, WriteRegisters};
    detail::put16(f + 2, addr);
    detail::put16(f + 4, count);
    f[6] = uint8_t(count * 2);
    for (uint16_t i = 0; i < count; ++i) detail::put16(f + 7 + 2 * i, values[i]);
    return multiple(f, size_t(7 + 2 * count));
  }
  Err write_coils(uint8_t unit, uint16_t addr, uint16_t count, const uint8_t* bits) {
    if (count == 0 || count > 1968) return Err::Invalid;
    uint8_t f[kMaxFrame] = {unit, WriteCoils};
    detail::put16(f + 2, addr);
    detail::put16(f + 4, count);
    f[6] = uint8_t((count + 7) / 8);
    for (uint8_t i = 0; i < f[6]; ++i) f[7 + i] = bits[i];
    if (count % 8) f[6 + f[6]] &= uint8_t((1u << (count % 8)) - 1);   // unused high bits of the last byte: 0
    return multiple(f, size_t(7 + f[6]));
  }

 private:
  Err read_regs(uint8_t fc, uint8_t unit, uint16_t addr, uint16_t count, uint16_t* out) {
    if (unit == 0 || count == 0 || count > 125) return Err::Invalid;
    uint8_t q[8] = {unit, fc};
    detail::put16(q + 2, addr);
    detail::put16(q + 4, count);
    uint8_t a[kMaxFrame];
    Err e = transact(q, 6, a, size_t(5 + 2 * count));
    if (e != Err::Ok) return e;
    if (a[2] != count * 2) return Err::Invalid;
    for (uint16_t i = 0; i < count; ++i) out[i] = detail::get16(a + 3 + 2 * i);
    return Err::Ok;
  }
  Err read_bits(uint8_t fc, uint8_t unit, uint16_t addr, uint16_t count, uint8_t* out) {
    if (unit == 0 || count == 0 || count > 2000) return Err::Invalid;
    uint8_t q[8] = {unit, fc};
    detail::put16(q + 2, addr);
    detail::put16(q + 4, count);
    const size_t bytes = (count + 7u) / 8u;
    uint8_t a[kMaxFrame];
    Err e = transact(q, 6, a, 5 + bytes);
    if (e != Err::Ok) return e;
    if (a[2] != bytes) return Err::Invalid;
    for (size_t i = 0; i < bytes; ++i) out[i] = a[3 + i];
    return Err::Ok;
  }
  Err single(uint8_t* f) {   // 5, 6: the answer echoes the request
    uint8_t a[8];
    Err e = transact(f, 6, a, 8);
    if (e != Err::Ok || f[0] == 0) return e;   // broadcast: no answer to compare
    for (int i = 0; i < 6; ++i)
      if (a[i] != f[i]) return Err::Invalid;
    return Err::Ok;
  }
  Err multiple(uint8_t* f, size_t n) {   // 15, 16: the answer echoes address and count
    uint8_t a[8];
    Err e = transact(f, n, a, 8);
    if (e != Err::Ok || f[0] == 0) return e;
    for (int i = 0; i < 6; ++i)
      if (a[i] != f[i]) return Err::Invalid;
    return Err::Ok;
  }
  // Up to n bytes; stops after byte_timeout_ without a byte (libmodbus's "byte timeout").
  size_t rest(uint8_t* p, size_t n) {
    size_t k = 0;
    while (k < n) {
      const size_t got = port_.uart->read(p + k, n - k, byte_timeout_);
      if (got == 0) break;
      k += got;
    }
    return k;
  }
  // Sends q (n bytes, CRC added here) and reads an answer of `want` bytes (CRC included), or an exception.
  Err transact(uint8_t* q, size_t n, uint8_t* a, size_t want) {
    exception_ = 0;
    uint8_t junk[16];
    while (port_.uart->read(junk, sizeof junk) > 0) {}   // stale bytes from an earlier, late answer
    const uint32_t since = micros() - last_us_;
    if (since < gap_) delay_us(gap_ - since);
    detail::seal(q, n);
    port_.write(q, n + 2);
    last_us_ = micros();
    if (q[0] == 0) return Err::Ok;   // broadcast: nobody answers
    size_t k = port_.uart->read(a, 1, timeout_);
    if (k == 0) return Err::Timeout;
    k += rest(a + 1, 1);
    if (k == 2 && (a[1] & 0x80)) want = 5;
    if (k == 2) k += rest(a + 2, want - 2);
    last_us_ = micros();
    if (k < 2 || a[0] != q[0] || (a[1] & 0x7F) != q[1]) return k < want ? Err::Timeout : Err::Invalid;
    if (k < want) return Err::Timeout;
    if (!detail::sealed(a, want)) return Err::Invalid;
    if (a[1] & 0x80) {
      exception_ = a[2];
      return Err::Nack;
    }
    return Err::Ok;
  }

  detail::Port port_;
  uint32_t gap_;
  uint32_t timeout_ = 200;
  uint32_t byte_timeout_ = 50;
  uint32_t last_us_ = 0;
  uint8_t exception_ = 0;
};

class Slave {
 public:
  // Called after the master wrote registers or coils (fc 5, 6, 15, 16): first address and count.
  using WriteCallback = void (*)(void* ctx, uint8_t fc, uint16_t addr, uint16_t count);

  Slave(Uart& uart, uint8_t unit) : port_{&uart, nullptr}, unit_(unit) {}
  Slave(Rs485& bus, uint8_t unit) : port_{&bus.uart(), &bus}, unit_(unit) {}
  Slave(const Slave&) = delete;
  Slave& operator=(const Slave&) = delete;

  // Tables the master may use; addresses start .. start + n - 1. Bits packed LSB first, 8 per byte.
  void holding(uint16_t* regs, uint16_t n, uint16_t start = 0) { hold_ = {regs, n, start}; }
  void input(const uint16_t* regs, uint16_t n, uint16_t start = 0) { in_ = {const_cast<uint16_t*>(regs), n, start}; }
  void coils(uint8_t* bits, uint16_t n, uint16_t start = 0) { coil_ = {bits, n, start}; }
  void discrete(const uint8_t* bits, uint16_t n, uint16_t start = 0) { disc_ = {const_cast<uint8_t*>(bits), n, start}; }
  void on_write(WriteCallback cb, void* ctx = nullptr) { cb_ = cb; ctx_ = ctx; }
  uint8_t unit() const { return unit_; }
  uint32_t requests() const { return requests_; }   // frames for this unit (or broadcast) handled so far

  // Reads what has arrived and answers at most one request. Call it often (every few ms at 9600 baud).
  // Returns true when a request for this unit (or a broadcast) was handled.
  bool poll() {
    if (n_ < sizeof buf_) {
      size_t k = port_.uart->read(buf_ + n_, sizeof buf_ - n_);
      if (k) {
        n_ += k;
        last_us_ = micros();
      }
    }
    if (n_ == 0) return false;
    const size_t want = frame_length();
    if (want == 0 || n_ < want) {
      if (micros() - last_us_ <= kSilenceUs && n_ < sizeof buf_) return false;   // more may come
      // silence: a whole frame with a function we do not serve gets "illegal function"; the rest is dropped
      const bool ours = want == 0 && n_ >= 4 && detail::sealed(buf_, n_) && (buf_[0] == unit_ || buf_[0] == 0);
      if (ours) {
        ++requests_;
        answer();
      }
      n_ = 0;
      return ours;
    }
    bool handled = false;
    if (detail::sealed(buf_, want) && (buf_[0] == unit_ || buf_[0] == 0)) {
      handled = true;
      ++requests_;
      answer();
    }
    for (size_t i = want; i < n_; ++i) buf_[i - want] = buf_[i];
    n_ -= want;
    return handled;
  }

 private:
  // A half frame is dropped after this silence. Longer than the standard's 3.5 characters for the same reason
  // as the master's byte timeout; a master waits longer than this before it asks again.
  static constexpr uint32_t kSilenceUs = 50000;
  struct Regs { uint16_t* p; uint16_t n, start; };
  struct Bits { uint8_t* p; uint16_t n, start; };

  // Request length from the bytes so far; 0: not known yet or not a function we serve (dropped on silence).
  size_t frame_length() const {
    if (n_ < 2) return 0;
    switch (buf_[1]) {
      case ReadCoils: case ReadDiscrete: case ReadHolding: case ReadInput: case WriteCoil: case WriteRegister: return 8;
      case WriteCoils: case WriteRegisters: return n_ < 7 ? 0 : size_t(9 + buf_[6]);
      default: return 0;
    }
  }
  static bool in(uint16_t start, uint16_t n, uint16_t addr, uint16_t count) {
    return count && addr >= start && uint32_t(addr - start) + count <= n;
  }
  static bool bit(const Bits& b, uint16_t i) { return (b.p[i / 8] >> (i % 8)) & 1; }
  static void set_bit(Bits& b, uint16_t i, bool v) {
    if (v) b.p[i / 8] |= uint8_t(1u << (i % 8));
    else b.p[i / 8] &= uint8_t(~(1u << (i % 8)));
  }

  void answer() {
    const uint8_t fc = buf_[1];
    const uint16_t addr = detail::get16(buf_ + 2);
    const uint16_t val = detail::get16(buf_ + 4);   // count, or the value of 5 / 6
    uint8_t a[kMaxFrame] = {buf_[0], fc};
    size_t n = 0;
    uint8_t ex = 0;
    switch (fc) {
      case ReadHolding:
      case ReadInput: {
        const Regs& r = fc == ReadHolding ? hold_ : in_;
        if (val == 0 || val > 125) { ex = IllegalValue; break; }
        if (!r.p || !in(r.start, r.n, addr, val)) { ex = IllegalAddress; break; }
        a[2] = uint8_t(val * 2);
        for (uint16_t i = 0; i < val; ++i) detail::put16(a + 3 + 2 * i, r.p[addr - r.start + i]);
        n = 3 + a[2];
        break;
      }
      case ReadCoils:
      case ReadDiscrete: {
        const Bits& b = fc == ReadCoils ? coil_ : disc_;
        if (val == 0 || val > 2000) { ex = IllegalValue; break; }
        if (!b.p || !in(b.start, b.n, addr, val)) { ex = IllegalAddress; break; }
        a[2] = uint8_t((val + 7) / 8);
        for (uint16_t i = 0; i < a[2]; ++i) a[3 + i] = 0;
        for (uint16_t i = 0; i < val; ++i)
          if (bit(b, uint16_t(addr - b.start + i))) a[3 + i / 8] |= uint8_t(1u << (i % 8));
        n = 3 + a[2];
        break;
      }
      case WriteRegister:
        if (!hold_.p || !in(hold_.start, hold_.n, addr, 1)) { ex = IllegalAddress; break; }
        hold_.p[addr - hold_.start] = val;
        n = 6;
        break;
      case WriteCoil:
        if (val != 0xFF00 && val != 0x0000) { ex = IllegalValue; break; }
        if (!coil_.p || !in(coil_.start, coil_.n, addr, 1)) { ex = IllegalAddress; break; }
        set_bit(coil_, uint16_t(addr - coil_.start), val == 0xFF00);
        n = 6;
        break;
      case WriteRegisters:
        if (val == 0 || val > 123 || buf_[6] != val * 2) { ex = IllegalValue; break; }
        if (!hold_.p || !in(hold_.start, hold_.n, addr, val)) { ex = IllegalAddress; break; }
        for (uint16_t i = 0; i < val; ++i) hold_.p[addr - hold_.start + i] = detail::get16(buf_ + 7 + 2 * i);
        n = 6;
        break;
      case WriteCoils:
        if (val == 0 || val > 1968 || buf_[6] != (val + 7) / 8) { ex = IllegalValue; break; }
        if (!coil_.p || !in(coil_.start, coil_.n, addr, val)) { ex = IllegalAddress; break; }
        for (uint16_t i = 0; i < val; ++i) set_bit(coil_, uint16_t(addr - coil_.start + i), (buf_[7 + i / 8] >> (i % 8)) & 1);
        n = 6;
        break;
      default:
        ex = IllegalFunction;
    }
    if (!ex && n == 6) {
      for (int i = 2; i < 6; ++i) a[i] = buf_[i];   // 5, 6, 15, 16 echo address and value / count
      if (cb_) cb_(ctx_, fc, addr, fc == WriteCoil || fc == WriteRegister ? 1 : val);
    }
    if (buf_[0] == 0) return;   // broadcast: no answer
    if (ex) {
      a[1] = uint8_t(fc | 0x80);
      a[2] = ex;
      n = 3;
    }
    detail::seal(a, n);
    port_.write(a, n + 2);
  }

  detail::Port port_;
  uint8_t unit_;
  Regs hold_{}, in_{};
  Bits coil_{}, disc_{};
  WriteCallback cb_ = nullptr;
  void* ctx_ = nullptr;
  uint8_t buf_[kMaxFrame];
  size_t n_ = 0;
  uint32_t last_us_ = 0;
  uint32_t requests_ = 0;
};

}  // namespace modbus
}  // namespace verino
