// Native (host) backend: runs Core and drivers on the PC for unit tests. Apache-2.0.
// Not used on hardware, so it may use the standard library and the heap.
#if !defined(ESP_PLATFORM) && !defined(USE_HAL_DRIVER)
#include "verino.h"
#include "verino_native.h"

#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace verino {
namespace {

struct PinState {
  bool configured = false;
  PinMode mode = Input;
  bool level = false;
  Pin::Callback fall = nullptr, rise = nullptr;
  void* fall_ctx = nullptr;
  void* rise_ctx = nullptr;
};

struct Txn {
  uint8_t addr = 0;
  std::vector<uint8_t> w, r;
  bool is_read = false;
  bool any = false;   // "?N": read length only
  size_t rn = 0;
  Err result = Err::Ok;
  int line = 0;
};

struct State {
  uint32_t us = 0;
  PinState pins[256];
  bool script = false;
  std::vector<Txn> txns;
  size_t next = 0;
  std::string error, trace, log;
  bool quiet = false;
  native::FatalHandler fatal = nullptr;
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

std::string describe(uint8_t addr, const uint8_t* w, size_t wn, size_t rn, bool is_read) {
  char a[8];
  format(a, sizeof a, " %02X", addr);
  std::string s = is_read ? "R" : "W";
  s += a;
  s += hex(w, wn);
  if (is_read) s += " > ?" + std::to_string(rn);
  return s;
}

void fail(const std::string& msg) {
  if (st().error.empty()) st().error = msg;
}

Err transfer(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, bool is_read) {
  State& s = st();
  std::string seen = describe(addr, w, wn, rn, is_read);
  s.trace += seen + "\n";
  if (!s.script) return Err::Nack;
  if (s.next >= s.txns.size()) {
    fail("unexpected I2C transaction after the script ended: " + seen);
    return Err::Invalid;
  }
  const Txn& t = s.txns[s.next];
  bool match = t.addr == addr && t.is_read == is_read && t.w.size() == wn &&
               std::memcmp(t.w.data(), w, wn) == 0 && (!is_read || t.rn == rn);
  if (!match) {
    std::string want = describe(t.addr, t.w.data(), t.w.size(), t.rn, t.is_read);
    fail("I2C script line " + std::to_string(t.line) + ": expected " + want + ", got " + seen);
    // Keep the rest of the replay meaningful: do not consume the line.
    return Err::Invalid;
  }
  ++s.next;
  if (t.result != Err::Ok) return t.result;
  if (is_read) {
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

uint32_t millis() { return st().us / 1000; }
uint32_t micros() { return st().us; }
void delay_ms(uint32_t ms) { st().us += ms * 1000; }
void delay_us(uint32_t us) { st().us += us; }

bool Pin::begin() {
  PinState& p = st().pins[id_];
  p.configured = true;
  p.mode = mode_;
  p.level = mode_ == InputPullup;
  return true;
}
void Pin::high() { st().pins[id_].level = true; }
void Pin::low() { st().pins[id_].level = false; }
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
Err I2c::write(uint8_t addr, const uint8_t* d, size_t n) {
  return transfer(addr, d, n, nullptr, 0, false);
}
Err I2c::write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  return transfer(addr, w, wn, r, rn, true);
}

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog('I', f, ap); va_end(ap); }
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
void reset() {
  State& s = st();
  native::FatalHandler h = s.fatal;
  bool quiet = s.quiet;
  s.~State();
  new (&s) State();
  s.fatal = h;
  s.quiet = quiet;
}
void set_micros(uint32_t us) { st().us = us; }
void advance_ms(uint32_t ms) { st().us += ms * 1000; }

bool pin_configured(PinId id) { return st().pins[id].configured; }
PinMode pin_mode(PinId id) { return st().pins[id].mode; }
bool pin_level(PinId id) { return st().pins[id].level; }
void drive(PinId id, bool level) {
  PinState& p = st().pins[id];
  bool old = p.level;
  p.level = level;
  if (old && !level && p.fall) p.fall(p.fall_ctx);
  if (!old && level && p.rise) p.rise(p.rise_ctx);
}

bool i2c_load(const char* script) {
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
      s.error = "I2C script line " + std::to_string(line_no) + ": " + why;
      s.txns.clear();
      return false;
    };
    Txn t;
    t.line = line_no;
    if (tok[0] == "R") t.is_read = true;
    else if (tok[0] != "W") return bad("starts with '" + tok[0] + "', expected W or R");
    if (tok.size() < 2 || !parse_byte(tok[1].c_str(), t.addr) || t.addr > 0x7F)
      return bad("missing or invalid 7-bit address");
    size_t i = 2;
    bool after = false;
    for (; i < tok.size(); ++i) {
      const std::string& x = tok[i];
      if (x == "=") break;
      if (x == ">") {
        if (!t.is_read || after) return bad("'>' only once and only in an R line");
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
    if (t.is_read && !after) return bad("R line needs '> data'");
    if (!t.any) t.rn = t.r.size();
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
bool i2c_done() {
  State& s = st();
  if (!s.error.empty()) return false;
  if (s.next < s.txns.size()) {
    fail("I2C script line " + std::to_string(s.txns[s.next].line) + " was never used");
    return false;
  }
  return true;
}
const char* i2c_error() { return st().error.c_str(); }
const char* i2c_trace() { return st().trace.c_str(); }

const char* log_text() { return st().log.c_str(); }
void log_quiet(bool quiet) { st().quiet = quiet; }
void set_fatal_handler(FatalHandler handler) { st().fatal = handler; }
}  // namespace native
}  // namespace verino
#endif
