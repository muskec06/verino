// Native (host) backend: runs Core and drivers on the PC for unit tests. Apache-2.0.
// Not used on hardware, so it may use the standard library and the heap.
#if !defined(ESP_PLATFORM) && !defined(USE_HAL_DRIVER) && !defined(VR_BACKEND_MCUX) && !defined(VR_BACKEND_NRF52) && !defined(VR_BACKEND_NUMICRO) && !defined(VR_BACKEND_SAMD21)
#include "verino.h"
#include "verino_native.h"
#include "verino_net.h"
#include "verino_partition.h"
#include "verino_settings.h"
#include "verino_sleep.h"
#include "verino_power.h"
#include "verino_watchdog.h"
#include "verino_can.h"
#include <deque>
#include <algorithm>

#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <new>
#include <map>
#include <string>
#include <vector>

namespace verino {
namespace {

struct PinState {
  bool configured = false;
  PinMode mode = Input;
  bool level = false;
  bool analog = false, analog_busy = false;   // AnalogIn::begin() ran; reads fail
  uint32_t pwm_hz = 0;
  uint16_t pwm_permille = 0;
  int8_t pwm_timer = -1;
  int16_t dac = -1;                  // AnalogOut value, -1 before begin()
  int8_t counter = -1;               // index of the Counter / Encoder slot fed by this pin
  uint8_t counter_edges = 0;         // Counter: bit 0 rising, bit 1 falling
  uint16_t mv = 0;
  uint16_t (*wave)(uint64_t us) = nullptr;   // analog_set_wave: the voltage at each sample's time
  Pin::Callback fall = nullptr, rise = nullptr;
  void* fall_ctx = nullptr;
  void* rise_ctx = nullptr;
};

enum Kind : char { I2cWrite = 'W', I2cRead = 'R', SpiSeq = 'S', SpiDuplex = 'X' };

struct Txn {
  Kind kind = I2cWrite;
  uint8_t addr = 0;  // I2C address or SPI chip-select pin
  std::vector<uint8_t> w, r;
  bool any = false;   // "?N": read length only
  size_t rn = 0;
  Err result = Err::Ok;
  int line = 0;
};

struct State {
  struct Sleep { uint8_t wake = 0; unsigned deep = 0; uint32_t deep_ms = 0; PinId deep_pin = kNoPin; } sleep;
  struct CanPort { std::deque<can::Frame> sent; native::CanSendHook fn = nullptr; void* ctx = nullptr; bool ack = true;
                   std::vector<Can*> nodes; } can[4];
  struct UartHook { native::UartWriteHook fn = nullptr; void* ctx = nullptr; } uart_hook[8];
  struct Wdt { uint32_t timeout_ms = 0; uint32_t fed_ms = 0; uint8_t reset = 0; unsigned restarts = 0; } wdt;
  std::map<std::string, std::pair<uint8_t, std::vector<uint8_t>>> settings;   // "ns/key" -> kind, bytes
  std::map<std::string, std::vector<uint8_t>> partitions;   // name -> bytes
  struct Net { bool link = true, started = false, up = false; net::ChangeCallback cb = nullptr; void* ctx = nullptr;
               int64_t sntp_s = 0; uint64_t sntp_at_us = 0; bool synced = false; } net;
  uint32_t us = 0;
  PinState pins[256];
  PinId last_low = kNoPin;
  struct RegDevice { uint8_t addr; uint8_t regs[256]; uint8_t ptr; };
  std::vector<RegDevice> reg_devices;   // native::i2c_device: register-file devices   // the output most recently driven low: CS of an Spi::transfer with kNoPin
  bool script = false;
  std::vector<Txn> txns;
  size_t next = 0;
  std::string error, trace, log;
  std::string rx[8], tx[8];
  uint32_t baud[8] = {};
  bool quiet = false;
  native::FatalHandler fatal = nullptr;
  int irq_depth = 0;
  uint32_t timer_hz[8] = {};   // simulated PWM timers
  uint8_t timer_used[8] = {};
  struct Count { bool encoder = false; PinId a = 0, b = 0; int64_t value = 0; };
  std::vector<Count> counts;     // Counter / Encoder hardware
  uint64_t clock = 0;            // 64-bit time behind us, so timers survive the 32-bit wrap
  struct Tim { uint32_t hz; Timer::Callback cb; void* ctx; uint64_t t0, k; bool running, pending; };
  std::vector<Tim> timers;       // vr::Timer: tick k fires at t0 + k * 1e6 / hz (rounded)
  bool in_isr = false;
  struct Stream { bool on; PinId pin; uint32_t hz; uint64_t t0, taken; } stream{};   // vr::AnalogStream
  struct Pending { Pin::Callback cb; void* ctx; int timer = -1; };
  std::vector<Pending> pending;  // edges that arrived while a NoIrq was held
};

State& st() {
  static State s;
  return s;
}

std::string hex(const uint8_t* d, size_t n) {
  std::string s;
  char b[4];
  for (size_t i = 0; i < n; ++i) {
    format(b, sizeof b, " %02X", d[i]);
    s += b;
  }
  return s;
}

std::string describe(Kind k, uint8_t addr, const uint8_t* w, size_t wn, const uint8_t* r, size_t rn,
                     bool any) {
  char a[8];
  format(a, sizeof a, "%c %02X", char(k), addr);
  std::string s = a;
  s += hex(w, wn);
  bool show_read = k == I2cRead || k == SpiDuplex || rn > 0;
  if (show_read) s += r && !any ? " >" + hex(r, rn) : " > ?" + std::to_string(rn);
  return s;
}

void fail(const std::string& msg) {
  if (st().error.empty()) st().error = msg;
}

Err transfer(Kind k, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  State& s = st();
  std::string seen = describe(k, addr, w, wn, nullptr, rn, true);
  s.trace += seen + "\n";
  if (k == I2cWrite || k == I2cRead) {   // a register-file device answers before the script
    for (State::RegDevice& d : s.reg_devices) {
      if (d.addr != addr) continue;
      if (wn) {
        d.ptr = w[0];
        for (size_t i = 1; i < wn; ++i) d.regs[d.ptr++] = w[i];
      }
      for (size_t i = 0; i < rn; ++i) r[i] = d.regs[d.ptr++];
      return Err::Ok;
    }
  }
  if (!s.script) {
    if (r) std::memset(r, 0, rn);
    return k == I2cWrite || k == I2cRead ? Err::Nack : Err::Ok;
  }
  if (s.next >= s.txns.size()) {
    fail("unexpected bus transaction after the script ended: " + seen);
    return Err::Invalid;
  }
  const Txn& t = s.txns[s.next];
  bool match = t.kind == k && t.addr == addr && t.w.size() == wn &&
               (wn == 0 || std::memcmp(t.w.data(), w, wn) == 0) && t.rn == rn;
  if (!match) {
    std::string want = describe(t.kind, t.addr, t.w.data(), t.w.size(), nullptr, t.rn, true);
    fail("script line " + std::to_string(t.line) + ": expected " + want + ", got " + seen);
    return Err::Invalid;  // the line is not consumed, so the rest of the replay stays meaningful
  }
  ++s.next;
  if (t.result != Err::Ok) return t.result;
  if (rn) {
    if (t.any) std::memset(r, 0, rn);
    else std::memcpy(r, t.r.data(), rn);
  }
  return Err::Ok;
}

void vlog(char tag, const char* fmt, va_list ap) {
  char buf[256];
  size_t n = format(buf, sizeof buf, "[%c] ", tag);
  vformat(buf + n, sizeof buf - n, fmt, ap);
  State& s = st();
  s.log += buf;
  s.log += '\n';
  if (!s.quiet) {
    std::fputs(buf, stdout);
    std::fputc('\n', stdout);
  }
}

bool parse_byte(const char* tok, uint8_t& out) {
  char* end = nullptr;
  unsigned long v = std::strtoul(tok, &end, 16);
  if (!*tok || *end || v > 0xFF) return false;
  out = uint8_t(v);
  return true;
}

}  // namespace

namespace {
uint64_t tick_at(const State::Tim& t) { return t.t0 + (t.k * 1000000u + t.hz / 2) / t.hz; }

// Moves the clock forward and runs the timers that are due, in time order, each at its own time.
// Inside a timer callback (interrupt context) time only moves on.
void run_clock(uint64_t us) {
  State& s = st();
  uint64_t end = s.clock + us;
  while (!s.in_isr) {
    State::Tim* due = nullptr;
    for (State::Tim& t : s.timers)
      if (t.running && tick_at(t) <= end && (!due || tick_at(t) < tick_at(*due))) due = &t;
    if (!due) break;
    s.clock = tick_at(*due);
    s.us = uint32_t(s.clock);
    ++due->k;
    if (s.irq_depth > 0) {   // masked: pending once, like an interrupt flag
      if (!due->pending) {
        due->pending = true;
        s.pending.push_back({due->cb, due->ctx, int(due - s.timers.data())});
      }
      continue;
    }
    s.in_isr = true;
    due->cb(due->ctx);
    s.in_isr = false;
  }
  s.clock = end;
  s.us = uint32_t(end);
}
}  // namespace

uint32_t millis() { return st().us / 1000; }
uint32_t micros() { return st().us; }
uint64_t millis64() { return st().clock / 1000; }
uint64_t micros64() { return st().clock; }
void delay_ms(uint32_t ms) { run_clock(uint64_t(ms) * 1000); }
void delay_us(uint32_t us) { run_clock(us); }

NoIrq::NoIrq() : state_(0) { ++st().irq_depth; }
NoIrq::~NoIrq() {
  State& s = st();
  if (--s.irq_depth > 0) return;
  // Like the NVIC: interrupts that became pending while masked run when the mask is lifted.
  std::vector<State::Pending> run;
  run.swap(s.pending);
  for (const State::Pending& p : run) {
    if (p.timer >= 0) {
      State::Tim& t = s.timers[size_t(p.timer)];
      t.pending = false;
      if (!t.running) continue;   // stopped while masked: its flag is cleared
    }
    p.cb(p.ctx);
  }
}

Err Pin::begin() {
  PinState& p = st().pins[id_];
  p.configured = true;
  p.mode = mode_;
  p.level = mode_ == InputPullup || mode_ == OpenDrain;
  return Err::Ok;
}
void Pin::high() { st().pins[id_].level = true; }
void Pin::low() { st().pins[id_].level = false; st().last_low = id_; }
void Pin::toggle() { st().pins[id_].level = !st().pins[id_].level; }
bool Pin::read() const { return st().pins[id_].level; }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) {
  PinState& p = st().pins[id_];
  if (edge) { p.rise = cb; p.rise_ctx = ctx; }
  else { p.fall = cb; p.fall_ctx = ctx; }
}

Err I2c::begin() { return Err::Ok; }
Err I2c::limit(uint32_t max_hz) { if (hz_ > max_hz) hz_ = max_hz; return Err::Ok; }
Err AnalogIn::begin() {
  st().pins[pin_].analog = true;
  channel_ = 0;
  return Err::Ok;
}

std::optional<uint16_t> AnalogIn::read_mv() {
  const PinState& p = st().pins[pin_];
  if (!p.analog || p.analog_busy || st().stream.on) return std::nullopt;   // a stream owns the ADC
  return p.mv > 3300 ? uint16_t(3300) : p.mv;
}

std::optional<uint16_t> AnalogIn::read_raw() {
  auto mv = read_mv();
  if (!mv) return std::nullopt;
  return uint16_t((uint32_t(*mv) * 4095u + 1650u) / 3300u);
}

// AnalogStream: sample k (k = 1, 2, ...) is taken at t0 + floor(k * 1e6 / hz) on the simulated clock,
// from analog_set_wave() if given, else the pin's voltage; a ring of VR_ANALOG_STREAM_SAMPLES drops the
// oldest when the program reads too late.
#ifndef VR_ANALOG_STREAM_SAMPLES
#define VR_ANALOG_STREAM_SAMPLES 256
#endif
namespace {
uint64_t stream_produced() {   // samples taken since begin(): k with floor(k * 1e6 / hz) <= now - t0
  const State& s = st();
  return ((s.clock - s.stream.t0 + 1) * s.stream.hz - 1) / 1000000u;
}
uint16_t stream_sample(uint64_t k) {
  const State& s = st();
  const PinState& p = s.pins[s.stream.pin];
  uint32_t mv = p.wave ? p.wave(s.stream.t0 + k * 1000000u / s.stream.hz) : p.mv;
  if (mv > 3300) mv = 3300;
  return uint16_t((mv * 4095u + 1650u) / 3300u);
}
}  // namespace

Err AnalogStream::begin() {
  State& s = st();
  if (channel_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 1000000) return Err::Invalid;
  if (s.stream.on) return Err::Busy;
  s.stream = {true, pin_, hz_, s.clock, 0};
  s.pins[pin_].analog = true;
  channel_ = 0;
  return Err::Ok;
}
size_t AnalogStream::available() {
  State& s = st();
  if (channel_ == 0xFF) return 0;
  uint64_t produced = stream_produced();
  if (produced - s.stream.taken > VR_ANALOG_STREAM_SAMPLES) s.stream.taken = produced - VR_ANALOG_STREAM_SAMPLES;
  return size_t(produced - s.stream.taken);
}
size_t AnalogStream::read(uint16_t* raw, size_t n) {
  size_t k = available();
  if (k > n) k = n;
  for (size_t i = 0; i < k; ++i) raw[i] = stream_sample(++st().stream.taken);
  return k;
}
uint16_t AnalogStream::to_mv(uint16_t raw) const { return uint16_t((uint32_t(raw) * 3300u + 2047u) / 4095u); }

// PWM: the first timer that runs at hz_ and has a free channel, else an unused timer. top_ = 1000 counts.
Err Pwm::begin() {
  State& s = st();
  if (hz_ == 0) return Err::Invalid;
  for (uint8_t t = 0; t < 8; ++t) {
    if ((s.timer_hz[t] == hz_ || s.timer_hz[t] == 0) && s.timer_used[t] < 4) {
      s.timer_hz[t] = hz_;
      timer_ = t;
      channel_ = s.timer_used[t]++;
      top_ = 1000;
      s.pins[pin_].pwm_hz = hz_;
      s.pins[pin_].pwm_permille = 0;
      s.pins[pin_].pwm_timer = int8_t(t);
      return Err::Ok;
    }
  }
  log::error("no PWM timer left for %u Hz", unsigned(hz_));
  return Err::Busy;
}

bool Pwm::set_duty_permille(uint16_t permille) {
  if (timer_ == 0xFF) return false;
  st().pins[pin_].pwm_permille = permille > 1000 ? 1000 : permille;
  return true;
}

Err Pwm::set_hz(uint32_t hz) {
  if (timer_ == 0xFF || hz == 0) return Err::Invalid;
  State& s = st();
  s.timer_hz[timer_] = hz;
  for (auto& p : s.pins)
    if (p.pwm_timer == int8_t(timer_)) p.pwm_hz = hz;
  hz_ = hz;
  return Err::Ok;
}

// Counter / Encoder: a slot in State::counts fed by drive(); reads take the low 32 bits like the
// hardware backends after their overflow handling.
Err Counter::begin() {
  State& s = st();
  if (s.pins[pin_].counter >= 0) return Err::Busy;
  s.counts.push_back({});
  s.pins[pin_].counter = int8_t(s.counts.size() - 1);
  s.pins[pin_].counter_edges = edge_ == Edge::Rising ? 1 : edge_ == Edge::Falling ? 2 : 3;
  unit_ = uint8_t(s.counts.size() - 1);
  return Err::Ok;
}
uint32_t Counter::count() { return unit_ == 0xFF ? 0 : uint32_t(st().counts[unit_].value); }
void Counter::reset() { if (unit_ != 0xFF) st().counts[unit_].value = 0; }

Err Encoder::begin() {
  State& s = st();
  if (s.pins[a_].counter >= 0 || s.pins[b_].counter >= 0 || a_ == b_) return Err::Busy;
  State::Count c;
  c.encoder = true;
  c.a = a_;
  c.b = b_;
  s.counts.push_back(c);
  unit_ = uint8_t(s.counts.size() - 1);
  s.pins[a_].counter = s.pins[b_].counter = int8_t(unit_);
  return Err::Ok;
}
int32_t Encoder::position() { return unit_ == 0xFF ? 0 : int32_t(uint32_t(st().counts[unit_].value)); }
void Encoder::reset() { if (unit_ != 0xFF) st().counts[unit_].value = 0; }

// Simulated DAC like the ESP32: two 8-bit channels on pins 25 and 26.
Err AnalogOut::begin() {
  if (pin_ != 25 && pin_ != 26) {
    log::error("pin %u: no DAC channel (25 and 26 have one)", unsigned(pin_));
    return Err::Invalid;
  }
  PinState& p = st().pins[pin_];
  if (p.configured || p.counter >= 0 || p.pwm_hz) return Err::Busy;
  p.configured = true;
  p.dac = 0;
  channel_ = uint8_t(pin_ - 25);
  return Err::Ok;
}
bool AnalogOut::write_raw(uint8_t value) {
  if (channel_ == 0xFF) return false;
  st().pins[pin_].dac = value;
  return true;
}
bool AnalogOut::write_mv(uint16_t mv) { return write_raw(uint8_t(mv >= 3300 ? 255 : (uint32_t(mv) * 255 + 1650) / 3300)); }

Err Timer::begin() {
  State& s = st();
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 100000 || !cb_) return Err::Invalid;
  if (s.timers.size() >= 8) return Err::Busy;   // like a chip with a few free timers
  s.timers.push_back({hz_, cb_, ctx_, s.clock, 1, true, false});
  unit_ = uint8_t(s.timers.size() - 1);
  return Err::Ok;
}
void Timer::stop() { if (unit_ != 0xFF) st().timers[unit_].running = false; }
void Timer::start() {
  if (unit_ == 0xFF) return;
  State::Tim& t = st().timers[unit_];
  if (t.running) return;
  t.t0 = st().clock;
  t.k = 1;
  t.running = true;
}

Err I2c::do_write(uint8_t addr, const uint8_t* d, size_t n) {
  return transfer(I2cWrite, addr, d, n, nullptr, 0);
}
Err I2c::do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  return transfer(I2cRead, addr, w, wn, r, rn);
}

Err Spi::begin() { return Err::Ok; }
Err Spi::transfer(PinId cs, uint32_t, SpiMode, const uint8_t* w, size_t wn, uint8_t* r, size_t rn,
                  bool duplex) {
  if (duplex && wn != rn) return Err::Invalid;
  if (cs == kNoPin) {   // the caller drives CS: the device is the one whose CS is low now
    cs = st().last_low;
    if (cs == kNoPin || st().pins[cs].level) return Err::Nack;
    return verino::transfer(duplex ? SpiDuplex : SpiSeq, cs, w, wn, r, rn);
  }
  PinState& p = st().pins[cs];
  p.configured = true;
  p.mode = Output;
  p.level = true;  // CS idles high between transfers
  return verino::transfer(duplex ? SpiDuplex : SpiSeq, cs, w, wn, r, rn);
}

Err Uart::begin() {
  if (bus_.port >= 8) return Err::Invalid;
  st().baud[bus_.port] = baud_;
  return Err::Ok;
}
size_t Uart::write(const uint8_t* d, size_t n) {
  st().tx[bus_.port & 7].append(reinterpret_cast<const char*>(d), n);
  State::UartHook h = st().uart_hook[bus_.port & 7];
  if (h.fn) h.fn(h.ctx, d, n);   // a simulated device on the line may answer at once (uart_feed)
  return n;
}
Err Uart::flush(uint32_t) { return Err::Ok; }   // writes are complete at once on the host
size_t Uart::available() { return st().rx[bus_.port & 7].size(); }
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  std::string& q = st().rx[bus_.port & 7];
  // Nothing can arrive while the program waits on the host, so a wait only moves the clock.
  if (q.size() < n && timeout_ms) delay_ms(timeout_ms);
  size_t k = q.size() < n ? q.size() : n;
  std::memcpy(buf, q.data(), k);
  q.erase(0, k);
  return k;
}

namespace detail {
void log_raw(const char* s, size_t n) {   // Arduino layer: Serial, into the log capture as it comes
  State& st_ = st();
  st_.log.append(s, n);
  if (!st_.quiet) std::fwrite(s, 1, n, stdout);
}
}  // namespace detail

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog('I', f, ap); va_end(ap); }
void warn(const char* f, ...) { va_list ap; va_start(ap, f); vlog('W', f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog('E', f, ap); va_end(ap); }
void fatal(const char* f, ...) {
  va_list ap;
  va_start(ap, f);
  vlog('F', f, ap);
  va_end(ap);
  if (st().fatal) {
    const std::string& l = st().log;
    size_t start = l.rfind('\n', l.size() - 2);
    st().fatal(l.c_str() + (start == std::string::npos ? 0 : start + 1));
  }
  std::exit(1);
}
}  // namespace log

namespace detail { void system_init() {} }

namespace native {
void reset() {   // also erases vr::Settings (a fresh flash)
  State& s = st();
  native::FatalHandler h = s.fatal;
  bool quiet = s.quiet;
  s.~State();
  new (&s) State();
  s.fatal = h;
  s.quiet = quiet;
  power::off();
  set_supply_mv(3300);
}
void set_micros(uint32_t us) {   // a jump: no timer runs for the skipped time
  State& s = st();
  s.us = us;
  s.clock = us;
  for (State::Tim& t : s.timers) { t.t0 = s.clock; t.k = 1; }
}
void advance_ms(uint32_t ms) { run_clock(uint64_t(ms) * 1000); }
void advance_us(uint32_t us) { run_clock(us); }

bool pin_configured(PinId id) { return st().pins[id].configured; }
PinMode pin_mode(PinId id) { return st().pins[id].mode; }
bool pin_level(PinId id) { return st().pins[id].level; }
void analog_set_mv(PinId id, uint16_t mv) { st().pins[id].mv = mv; }
uint8_t* i2c_device(uint8_t addr) {
  State& s = st();
  for (State::RegDevice& d : s.reg_devices)
    if (d.addr == addr) return d.regs;
  s.reg_devices.push_back({addr, {}, 0});
  return s.reg_devices.back().regs;
}
void analog_set_wave(PinId id, uint16_t (*mv_at)(uint64_t us)) { st().pins[id].wave = mv_at; }
void analog_unavailable(PinId id, bool busy) { st().pins[id].analog_busy = busy; }
uint16_t pwm_duty_permille(PinId id) { return st().pins[id].pwm_permille; }
uint32_t pwm_hz(PinId id) { return st().pins[id].pwm_hz; }
int dac_raw(PinId id) { return st().pins[id].dac; }
uint16_t dac_mv(PinId id) {
  int r = st().pins[id].dac;
  return r < 0 ? 0 : uint16_t((uint32_t(r) * 3300 + 127) / 255);
}
void drive(PinId id, bool level) {
  PinState& p = st().pins[id];
  bool old = p.level;
  p.level = level;
  auto fire = [](Pin::Callback cb, void* ctx) {
    if (st().irq_depth > 0) st().pending.push_back({cb, ctx});
    else cb(ctx);
  };
  if (p.counter >= 0 && old != level) {   // counting hardware: no interrupt, not masked by NoIrq
    State::Count& c = st().counts[size_t(p.counter)];
    if (!c.encoder) {
      if ((level && (p.counter_edges & 1)) || (!level && (p.counter_edges & 2))) ++c.value;
    } else {
      // x4 decoding: an edge on A counts up when A != B afterwards; an edge on B when A == B.
      bool a = st().pins[c.a].level, b = st().pins[c.b].level;
      bool up = id == c.a ? a != b : a == b;
      c.value += up ? 1 : -1;
    }
  }
  if (old && !level && p.fall) fire(p.fall, p.fall_ctx);
  if (!old && level && p.rise) fire(p.rise, p.rise_ctx);
}

void pulses(PinId id, uint32_t n) {
  for (uint32_t i = 0; i < n; ++i) {
    drive(id, true);
    drive(id, false);
  }
}

void quadrature(PinId a, PinId b, int32_t counts) {
  // Forward: A leads B (00 -> 10 -> 11 -> 01 -> 00); each change is one count.
  for (int32_t i = 0; i < (counts < 0 ? -counts : counts); ++i) {
    bool la = st().pins[a].level, lb = st().pins[b].level;
    bool move_a = (la == lb) == (counts > 0);
    if (move_a) drive(a, !la);
    else drive(b, !lb);
  }
}

bool script_load(const char* script) {
  State& s = st();
  s.txns.clear();
  s.next = 0;
  s.error.clear();
  s.script = true;
  int line_no = 0;
  const char* p = script;
  while (*p) {
    const char* eol = std::strchr(p, '\n');
    std::string line(p, eol ? size_t(eol - p) : std::strlen(p));
    p = eol ? eol + 1 : p + line.size();
    ++line_no;
    size_t hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::vector<std::string> tok;
    for (size_t i = 0; i < line.size();) {
      while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
      size_t j = i;
      while (j < line.size() && !std::isspace(static_cast<unsigned char>(line[j]))) ++j;
      if (j > i) tok.push_back(line.substr(i, j - i));
      i = j;
    }
    if (tok.empty()) continue;
    auto bad = [&](const std::string& why) {
      s.error = "script line " + std::to_string(line_no) + ": " + why;
      s.txns.clear();
      return false;
    };
    Txn t;
    t.line = line_no;
    if (tok[0].size() != 1 || std::strchr("WRSX", tok[0][0]) == nullptr)
      return bad("starts with '" + tok[0] + "', expected W, R, S or X");
    t.kind = Kind(tok[0][0]);
    bool i2c = t.kind == I2cWrite || t.kind == I2cRead;
    if (tok.size() < 2 || !parse_byte(tok[1].c_str(), t.addr) || (i2c && t.addr > 0x7F))
      return bad(i2c ? "missing or invalid 7-bit address" : "missing or invalid chip-select pin");
    size_t i = 2;
    bool after = false;
    for (; i < tok.size(); ++i) {
      const std::string& x = tok[i];
      if (x == "=") break;
      if (x == ">") {
        if (t.kind == I2cWrite || after) return bad("'>' only once and not in a W line");
        after = true;
        continue;
      }
      if (after && x[0] == '?') {
        t.any = true;
        t.rn = std::strtoul(x.c_str() + 1, nullptr, 10);
        continue;
      }
      uint8_t b;
      if (!parse_byte(x.c_str(), b)) return bad("invalid byte '" + x + "'");
      (after ? t.r : t.w).push_back(b);
    }
    if ((t.kind == I2cRead || t.kind == SpiDuplex) && !after)
      return bad(std::string(1, char(t.kind)) + " line needs '> data'");
    if (!t.any) t.rn = t.r.size();
    if (t.kind == SpiDuplex && t.rn != t.w.size()) return bad("X line sends and receives the same length");
    if (i < tok.size()) {
      if (i + 1 >= tok.size()) return bad("'=' needs nack, timeout or busy");
      const std::string& r = tok[i + 1];
      if (r == "nack") t.result = Err::Nack;
      else if (r == "timeout") t.result = Err::Timeout;
      else if (r == "busy") t.result = Err::Busy;
      else return bad("unknown result '" + r + "'");
    }
    s.txns.push_back(std::move(t));
  }
  return true;
}
bool script_done() {
  State& s = st();
  if (!s.error.empty()) return false;
  if (s.next < s.txns.size()) {
    fail("script line " + std::to_string(s.txns[s.next].line) + " was never used");
    return false;
  }
  return true;
}
const char* script_error() { return st().error.c_str(); }
const char* trace() { return st().trace.c_str(); }

void uart_feed(uint8_t port, const char* text) { st().rx[port & 7] += text; }
void uart_feed(uint8_t port, const uint8_t* d, size_t n) {
  st().rx[port & 7].append(reinterpret_cast<const char*>(d), n);
}
const char* uart_output(uint8_t port) { return st().tx[port & 7].c_str(); }
size_t uart_take(uint8_t port, uint8_t* buf, size_t n) {
  std::string& q = st().tx[port & 7];
  size_t k = q.size() < n ? q.size() : n;
  std::memcpy(buf, q.data(), k);
  q.erase(0, k);
  return k;
}
void uart_on_write(uint8_t port, UartWriteHook fn, void* ctx) { st().uart_hook[port & 7] = {fn, ctx}; }
uint32_t uart_baud(uint8_t port) { return st().baud[port & 7]; }

const char* log_text() { return st().log.c_str(); }
void log_quiet(bool quiet) { st().quiet = quiet; }
void set_fatal_handler(FatalHandler handler) { st().fatal = handler; }
void net_link(bool up) {
  State::Net& n = st().net;
  n.link = up;
  bool now = n.started && up;
  if (now != n.up) {
    n.up = now;
    if (n.cb) n.cb(now, n.ctx);
  }
}
void net_sntp_time(int64_t unix_s) {
  st().net.sntp_s = unix_s;
  st().net.sntp_at_us = st().us;
}
}  // namespace native

// vr::net on the host: a simulated link (native::net_link), address 127.0.0.1. begin() does not wait:
// with the link down it returns Timeout at once, and the address comes when the test raises the link.
namespace net {
Err begin(const Wifi&, uint32_t) {
  State::Net& n = st().net;
  if (n.started) return Err::Busy;
  n.started = true;
  native::net_link(n.link);
  if (!n.up) return Err::Timeout;
  log::info("net: up 127.0.0.1 on native (sim)");
  return Err::Ok;
}
bool up() { return st().net.up; }
const char* ip() { return st().net.up ? "127.0.0.1" : ""; }
const char* link() { return "native (sim)"; }
void on_change(ChangeCallback cb, void* ctx) {
  st().net.ctx = ctx;
  st().net.cb = cb;
}
// SNTP on the host: answers at once when the test set a server time (native::net_sntp_time), else Timeout
// without waiting (the simulated clock does not move).
Err sync_time(const char* server, uint32_t) {
  State::Net& n = st().net;
  if (!n.up) return Err::Invalid;
  if (n.sntp_s == 0) return Err::Timeout;
  n.synced = true;
  log::info("net: time %lld from %s", static_cast<long long>(unix_time()), server);
  return Err::Ok;
}
bool time_synced() { return st().net.synced; }
int64_t unix_time() {
  const State::Net& n = st().net;
  return n.synced ? n.sntp_s + int64_t((st().us - n.sntp_at_us) / 1000000) : 0;
}
}  // namespace net
}  // namespace verino

// vr::Settings on the host: records in State (native::reset() erases them, like a fresh flash).
namespace verino::detail {
Err settings_put(void*&, const char* ns, const char* key, uint8_t kind, const void* data, size_t n) {
  const uint8_t* b = static_cast<const uint8_t*>(data);
  st().settings[std::string(ns) + "/" + key] = {kind, std::vector<uint8_t>(b, b + n)};
  return Err::Ok;
}
size_t settings_read(void*&, const char* ns, const char* key, uint8_t kind, void* out, size_t cap) {
  auto it = st().settings.find(std::string(ns) + "/" + key);
  if (it == st().settings.end() || it->second.first != kind) return 0;
  const std::vector<uint8_t>& v = it->second.second;
  if (out && v.size() <= cap) memcpy(out, v.data(), v.size());
  return v.size();
}
Err settings_erase(void*&, const char* ns, const char* key) {
  auto& m = st().settings;
  if (key) {
    m.erase(std::string(ns) + "/" + key);
  } else {
    std::string prefix = std::string(ns) + "/";
    for (auto it = m.begin(); it != m.end();) it = it->first.compare(0, prefix.size(), prefix) ? std::next(it) : m.erase(it);
  }
  return Err::Ok;
}
}  // namespace verino::detail

// vr::Partition on the host: bytes in State, made by the test. A write clears bits only, like flash.
namespace verino {
void native::partition(const char* name, size_t size) { st().partitions[name].assign(size, 0xFF); }
Err Partition::begin() {   // looked up each time: native::reset() takes the partitions away
  auto it = name_ ? st().partitions.find(name_) : st().partitions.end();
  if (it == st().partitions.end()) return Err::Invalid;
  part_ = &it->second;
  size_ = it->second.size();
  sector_ = 4096;
  write_ = 1;
  return Err::Ok;
}
Err Partition::read(size_t offset, void* out, size_t n) {
  if (begin() != Err::Ok || !inside(offset, n) || (n && !out)) return Err::Invalid;
  if (n) memcpy(out, st().partitions[name_].data() + offset, n);
  return Err::Ok;
}
Err Partition::write(size_t offset, const void* data, size_t n) {
  if (begin() != Err::Ok || !inside(offset, n) || (n && !data)) return Err::Invalid;
  for (size_t i = 0; i < n; ++i) st().partitions[name_][offset + i] &= static_cast<const uint8_t*>(data)[i];
  return Err::Ok;
}
Err Partition::erase(size_t offset, size_t n) {
  if (begin() != Err::Ok || !inside(offset, n) || offset % sector_ || n % sector_) return Err::Invalid;
  std::fill_n(st().partitions[name_].begin() + long(offset), n, uint8_t(0xFF));
  return Err::Ok;
}
}  // namespace verino

// vr::sleep on the host: light() moves the clock until the time or the wake pin; deep() is recorded.
namespace verino::native {
unsigned deep_sleep_count() { return st().sleep.deep; }
uint32_t deep_sleep_ms() { return st().sleep.deep_ms; }
PinId deep_sleep_pin() { return st().sleep.deep_pin; }
void set_wake_reason(uint8_t wake) { st().sleep.wake = wake; }
}  // namespace verino::native

namespace verino::sleep {
Wake reason() { return Wake(st().sleep.wake); }
Err light(uint32_t ms, PinId wake_pin, bool wake_level) {
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
  // without a timer the pin must come within an hour of simulated time
  for (uint32_t t = 0; ms == kNoTimer ? t < 3600000u : t < ms; ++t) {
    if (wake_pin != kNoPin && st().pins[wake_pin].level == wake_level) {
      st().sleep.wake = uint8_t(Wake::Pin);
      return Err::Ok;
    }
    native::advance_ms(1);
  }
  if (ms == kNoTimer) return Err::Timeout;
  st().sleep.wake = uint8_t(Wake::Timer);
  return Err::Ok;
}
Err deep(uint32_t ms, PinId wake_pin, bool) {
  if (ms == kNoTimer && wake_pin == kNoPin) return Err::Invalid;
  State::Sleep& s = st().sleep;
  ++s.deep;
  s.deep_ms = ms;
  s.deep_pin = wake_pin;
  log::info("sleep: deep %u ms (native: recorded, not restarted)", unsigned(ms));
  return Err::Ok;
}
}  // namespace verino::sleep

// vr::watchdog on the host: begin() and feed() are recorded against the simulated clock.
namespace verino::native {
uint32_t watchdog_timeout_ms() { return st().wdt.timeout_ms; }
bool watchdog_expired() {
  const State::Wdt& w = st().wdt;
  return w.timeout_ms && millis() - w.fed_ms >= w.timeout_ms;
}
void set_reset_reason(uint8_t reason) { st().wdt.reset = reason; }
unsigned restart_count() { return st().wdt.restarts; }
}  // namespace verino::native

namespace verino {
Reset reset_reason() { return Reset(st().wdt.reset); }
void restart() {
  ++st().wdt.restarts;
  log::info("restart (native: recorded, not restarted)");
}
namespace watchdog {
Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0 || timeout_ms > 3600000u) return Err::Invalid;
  st().wdt.timeout_ms = timeout_ms;
  st().wdt.fed_ms = millis();
  return Err::Ok;
}
void feed() { st().wdt.fed_ms = millis(); }
}  // namespace watchdog
}  // namespace verino

// vr::Can on the host: a bus per port shared by the program's Can objects and the test.
namespace verino {
Err Can::begin() {
  if (bus_.port >= 4 || bitrate_ == 0) return Err::Invalid;
  auto& nodes = st().can[bus_.port].nodes;   // native::reset() empties the bus: join again
  if (std::find(nodes.begin(), nodes.end(), this) == nodes.end()) nodes.push_back(this);
  started_ = true;
  return Err::Ok;
}
Err Can::send(const can::Frame& f, uint32_t timeout_ms) {
  if (!started_) return Err::Invalid;
  if (f.len > 8 || f.id > (f.ext ? 0x1FFFFFFFu : 0x7FFu)) return Err::Invalid;
  State::CanPort& p = st().can[bus_.port];
  if (!p.ack) {
    delay_ms(timeout_ms);
    return Err::Timeout;
  }
  p.sent.push_back(f);
  for (Can* other : p.nodes)
    if (other != this && other->accepts(f)) other->push(f);
  if (p.fn) p.fn(p.ctx, f);
  return Err::Ok;
}
Err Can::accept(uint32_t id, uint32_t mask, bool ext) {
  acc_id_ = id;
  acc_mask_ = mask;
  acc_ext_ = ext;
  return Err::Ok;
}
can::State Can::state() {
  if (!started_) return can::State::Stopped;
  return st().can[bus_.port].ack ? can::State::Active : can::State::Passive;
}
Err Can::recover() { return started_ ? Err::Ok : Err::Invalid; }
}  // namespace verino

namespace verino::native {
bool can_take(uint8_t port, can::Frame& f) {
  auto& q = st().can[port & 3].sent;
  if (q.empty()) return false;
  f = q.front();
  q.pop_front();
  return true;
}
void can_feed(uint8_t port, const can::Frame& f) {
  for (Can* c : st().can[port & 3].nodes)
    if (c->accepts(f)) c->push(f);
}
void can_on_send(uint8_t port, CanSendHook fn, void* ctx) {
  st().can[port & 3].fn = fn;
  st().can[port & 3].ctx = ctx;
}
void can_ack(uint8_t port, bool ack) { st().can[port & 3].ack = ack; }
}  // namespace verino::native
#endif
