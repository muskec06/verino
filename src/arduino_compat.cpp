// Arduino compatibility layer (src/arduino/): compiled only when a project opts in
// (custom_verino_arduino = yes defines VR_ARDUINO_COMPAT), so other programs pay nothing.
#if defined(VR_ARDUINO_COMPAT)
#include "arduino/Arduino.h"
#include "arduino/SPI.h"
#include "arduino/Wire.h"
#if defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#include "vr_hal.h"
#endif

namespace verino::detail {
void log_raw(const char* s, size_t n);   // per backend: the log console, without a prefix
}

// --- Pins: pinMode creates a vr::Pin for the pin in a small pool the first time, and changes its
// mode later; digitalWrite / digitalRead use that object.
namespace {
#ifndef VR_ARDUINO_PINS
#define VR_ARDUINO_PINS 16
#endif
alignas(vr::Pin) unsigned char g_pin_store[VR_ARDUINO_PINS][sizeof(vr::Pin)];
vr::PinId g_pin_id[VR_ARDUINO_PINS];
unsigned g_pin_count = 0;

vr::PinMode verino_mode(uint8_t mode) {
  switch (mode) {
    case OUTPUT: return vr::Output;
    case INPUT_PULLUP: return vr::InputPullup;
    case INPUT_PULLDOWN: return vr::InputPulldown;
    default: return vr::Input;
  }
}

vr::Pin* pin_of(uint8_t pin, bool create, uint8_t mode) {
  for (unsigned i = 0; i < g_pin_count; ++i)
    if (g_pin_id[i] == pin) return reinterpret_cast<vr::Pin*>(g_pin_store[i]);
  if (!create) return nullptr;
  if (g_pin_count == VR_ARDUINO_PINS) {
    vr::log::error("Arduino layer: more than %u pins used (VR_ARDUINO_PINS)", unsigned(VR_ARDUINO_PINS));
    return nullptr;
  }
  unsigned i = g_pin_count++;
  g_pin_id[i] = pin;
  // Constructed once per slot and never destroyed: vr::Pin registers itself by address.
  vr::Pin* p = ::new (static_cast<void*>(g_pin_store[i])) vr::Pin(pin, verino_mode(mode));
  p->begin();
  return p;
}
}  // namespace

void pinMode(uint8_t pin, uint8_t mode) {
  vr::Pin* p = pin_of(pin, false, mode);
  if (p) p->set_mode(verino_mode(mode));
  else pin_of(pin, true, mode);
}
void digitalWrite(uint8_t pin, uint8_t value) {
  vr::Pin* p = pin_of(pin, true, OUTPUT);   // Arduino allows writing before pinMode
  if (p) p->write(value != LOW);
}
int digitalRead(uint8_t pin) {
  vr::Pin* p = pin_of(pin, true, INPUT);
  return p && p->read() ? HIGH : LOW;
}

// --- Interrupts
namespace {
alignas(vr::NoIrq) unsigned char g_noirq_store[sizeof(vr::NoIrq)];
bool g_irq_off = false;
}  // namespace
void noInterrupts() {
  if (g_irq_off) return;
  ::new (static_cast<void*>(g_noirq_store)) vr::NoIrq();
  g_irq_off = true;
}
void interrupts() {
  if (!g_irq_off) return;
  g_irq_off = false;
  reinterpret_cast<vr::NoIrq*>(g_noirq_store)->~NoIrq();
}
void yield() {
  vr_arduino_tone_poll();
#if defined(ESP_PLATFORM)
  vr::delay_ms(0);   // taskYIELD
#endif
}
void attachInterrupt(uint8_t pin, void (*isr)(), int mode) {
  vr::Pin* p = pin_of(pin, true, INPUT);
  if (!p) return;
  p->on_falling(mode & FALLING ? isr : nullptr);
  p->on_rising(mode & RISING ? isr : nullptr);
}
void detachInterrupt(uint8_t pin) {
  vr::Pin* p = pin_of(pin, false, INPUT);
  if (!p) return;
  p->on_falling(nullptr);
  p->on_rising(nullptr);
}

// --- analogRead: a small pool of vr::AnalogIn, one per pin, created on first use.
namespace {
#ifndef VR_ARDUINO_ADC
#define VR_ARDUINO_ADC 8
#endif
alignas(vr::AnalogIn) unsigned char g_adc_store[VR_ARDUINO_ADC][sizeof(vr::AnalogIn)];
uint8_t g_adc_pin[VR_ARDUINO_ADC];
bool g_adc_ok[VR_ARDUINO_ADC];
unsigned g_adc_count = 0;
uint8_t g_adc_bits = 10;
}  // namespace
void analogReadResolution(uint8_t bits) {
  if (bits >= 1 && bits <= 16) g_adc_bits = bits;
}
int analogRead(uint8_t pin) {
  unsigned i = 0;
  while (i < g_adc_count && g_adc_pin[i] != pin) ++i;
  if (i == g_adc_count) {
    if (g_adc_count == VR_ARDUINO_ADC) {
      vr::log::error("Arduino layer: analogRead on more than %u pins (VR_ARDUINO_ADC)", unsigned(VR_ARDUINO_ADC));
      return -1;
    }
    auto* a = ::new (static_cast<void*>(g_adc_store[i])) vr::AnalogIn(pin);   // never destroyed: registered by address
    g_adc_pin[i] = pin;
    g_adc_ok[i] = a->begin() == vr::Err::Ok;   // logged by begin()
    ++g_adc_count;
  }
  if (!g_adc_ok[i]) return -1;
  const auto raw = reinterpret_cast<vr::AnalogIn*>(g_adc_store[i])->read_raw();
  if (!raw) return -1;
  // 12-bit raw to the chosen width, rounded and clipped (as Arduino-ESP32's analogReadResolution)
  uint32_t v = *raw;
  if (g_adc_bits >= 12) return int(v << (g_adc_bits - 12));
  const uint32_t sh = 12u - g_adc_bits, top = (1u << g_adc_bits) - 1;
  v = (v + (1u << (sh - 1))) >> sh;
  return int(v > top ? top : v);
}

// --- analogWrite: a small pool of vr::Pwm, one per pin, created on first use.
namespace {
#ifndef VR_ARDUINO_PWM
#define VR_ARDUINO_PWM 8
#endif
alignas(vr::Pwm) unsigned char g_pwm_store[VR_ARDUINO_PWM][sizeof(vr::Pwm)];
uint8_t g_pwm_pin[VR_ARDUINO_PWM];
unsigned g_pwm_count = 0;
uint32_t g_pwm_max = 255;
}  // namespace
void analogWriteResolution(uint8_t bits) {
  if (bits >= 1 && bits <= 16) g_pwm_max = (1u << bits) - 1;
}
void analogWrite(uint8_t pin, int value) {
  vr::Pwm* p = nullptr;
  for (unsigned i = 0; i < g_pwm_count && !p; ++i)
    if (g_pwm_pin[i] == pin) p = reinterpret_cast<vr::Pwm*>(g_pwm_store[i]);
  if (!p) {
    if (g_pwm_count == VR_ARDUINO_PWM) {
      vr::log::error("Arduino layer: analogWrite on more than %u pins (VR_ARDUINO_PWM)", unsigned(VR_ARDUINO_PWM));
      return;
    }
    unsigned i = g_pwm_count;
    p = ::new (static_cast<void*>(g_pwm_store[i])) vr::Pwm(pin, 1000);   // never destroyed: registered by address
    g_pwm_pin[i] = pin;
    ++g_pwm_count;
    if (p->begin() != vr::Err::Ok) return;   // logged by begin(); later writes to this pin do nothing
  }
  uint32_t v = value < 0 ? 0 : uint32_t(value) > g_pwm_max ? g_pwm_max : uint32_t(value);
  p->set_duty_permille(uint16_t((v * 1000 + g_pwm_max / 2) / g_pwm_max));
}

// --- tone: a square wave (50 %) from the same Pwm pool; set_hz moves the pin's timer. A duration ends at the
// next delay(), yield() or millis() after it ran out (the layer has no timer of its own), like a polled
// Arduino core. Other Pwm pins on the same timer change frequency with it (shared period).
namespace {
vr::Pwm* pwm_for(uint8_t pin) {
  for (unsigned i = 0; i < g_pwm_count; ++i)
    if (g_pwm_pin[i] == pin) return reinterpret_cast<vr::Pwm*>(g_pwm_store[i]);
  return nullptr;
}
uint8_t g_tone_pin = 0xFF;
uint32_t g_tone_end = 0;   // millis() when the tone stops; 0: plays until noTone
// Set by tone(): delay(), millis() and yield() poll through it, so a sketch without tone() links no Pwm code
// (on the STM32 the timer table alone is 1.6 KB of RAM).
void (*g_tone_off)(uint8_t) = nullptr;
}  // namespace
void tone(uint8_t pin, unsigned int frequency, unsigned long duration) {
  if (frequency == 0) { noTone(pin); return; }
  if (!pwm_for(pin)) analogWrite(pin, 0);   // takes a pool slot and starts the channel
  vr::Pwm* p = pwm_for(pin);
  if (!p || p->set_hz(frequency) != vr::Err::Ok) {
    vr::log::error("Arduino layer: tone(%u, %u Hz) not possible on this pin", unsigned(pin), frequency);
    return;
  }
  p->set_duty_permille(500);
  g_tone_pin = pin;
  g_tone_off = noTone;
  g_tone_end = duration ? (vr::millis() + uint32_t(duration)) | 1u : 0;   // | 1: never 0 when set
}
void noTone(uint8_t pin) {
  vr::Pwm* p = pwm_for(pin);
  if (p) p->set_duty_permille(0);
  if (pin == g_tone_pin) { g_tone_pin = 0xFF; g_tone_end = 0; }
}
void vr_arduino_tone_poll() {
  if (g_tone_end && int32_t(vr::millis() - g_tone_end) >= 0) g_tone_off(g_tone_pin);
}

volatile uint32_t* vr_arduino_port_out(uint8_t port) {
#if defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
  return &reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + 0x400u * port)->ODR;
#else
  (void)port;
  static volatile uint32_t dummy;
  return &dummy;
#endif
}
volatile uint32_t* vr_arduino_port_in(uint8_t port) {
#if defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
  return &reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + 0x400u * port)->IDR;
#else
  (void)port;
  static volatile uint32_t dummy;
  return &dummy;
#endif
}

// --- Print: numbers formatted by hand, no C library formatting (Core policy D-012).
size_t Print::print(const String& s) { return write(s.c_str(), s.length()); }
size_t Print::write(const char* s) { return s ? write(reinterpret_cast<const uint8_t*>(s), strlen(s)) : 0; }

size_t Print::print(unsigned long long v, int base) {
  if (base < 2 || base > 16) base = 10;
  char buf[65];
  char* p = buf + sizeof buf;
  do {
    unsigned d = unsigned(v % unsigned(base));
    *--p = char(d < 10 ? '0' + d : 'A' + d - 10);
    v /= unsigned(base);
  } while (v);
  return write(p, size_t(buf + sizeof buf - p));
}
size_t Print::print(long long v, int base) {
  if (base == 10 && v < 0) {
    size_t n = write(uint8_t('-'));
    return n + print(static_cast<unsigned long long>(-(v + 1)) + 1u, 10);
  }
  return print(static_cast<unsigned long long>(v), base);   // other bases: two's complement, as Arduino
}
size_t Print::print(long v, int base) {
  if (base != 10 && v < 0) return print(static_cast<unsigned long>(v), base);
  return print(static_cast<long long>(v), base);
}
size_t Print::print(unsigned long v, int base) { return print(static_cast<unsigned long long>(v), base); }

// As Arduino's printFloat: "nan", "inf", "ovf" above 4294967040, rounding at the last digit.
size_t Print::print(double v, int digits) {
  if (isnan(v)) return write("nan");
  if (isinf(v)) return write("inf");
  if (v > 4294967040.0 || v < -4294967040.0) return write("ovf");
  size_t n = 0;
  if (v < 0.0) { n += write(uint8_t('-')); v = -v; }
  double rounding = 0.5;
  for (int i = 0; i < digits; ++i) rounding /= 10.0;
  v += rounding;
  unsigned long whole = static_cast<unsigned long>(v);
  double rest = v - double(whole);
  n += print(whole, 10);
  if (digits > 0) n += write(uint8_t('.'));
  while (digits-- > 0) {
    rest *= 10.0;
    unsigned d = unsigned(rest);
    n += write(uint8_t('0' + d));
    rest -= d;
  }
  return n;
}

// --- Serial: the log console (write only).
namespace {
size_t serial_write(Print*, const uint8_t* data, size_t n) {
  verino::detail::log_raw(reinterpret_cast<const char*>(data), n);
  return n;
}
}  // namespace
HardwareSerial::HardwareSerial() : Stream(serial_write) {}
HardwareSerial Serial;

// --- Wire
namespace {
uint8_t wire_code(vr::Err e) {
  switch (e) {
    case vr::Err::Ok: return 0;
    case vr::Err::Nack: return 2;
    case vr::Err::Timeout: return 5;
    default: return 4;
  }
}
}  // namespace

uint8_t TwoWire::flush_held() {
  if (!held_) return 0;
  held_ = false;
  return wire_code(bus_->write(addr_, tx_, tx_len_));
}
void TwoWire::beginTransmission(uint8_t addr) {
  flush_held();
  addr_ = addr;
  tx_len_ = 0;
  tx_overflow_ = false;
}
size_t TwoWire::write(uint8_t b) {
  if (tx_len_ == sizeof tx_) { tx_overflow_ = true; return 0; }
  tx_[tx_len_++] = b;
  return 1;
}
size_t TwoWire::write(const uint8_t* data, size_t n) {
  size_t k = 0;
  while (k < n && write(data[k])) ++k;
  return k;
}
uint8_t TwoWire::endTransmission(bool stop) {
  if (tx_overflow_) return 1;
  if (!stop) { held_ = true; return 0; }   // sent with the next requestFrom
  return wire_code(bus_->write(addr_, tx_, tx_len_));
}
uint8_t TwoWire::requestFrom(uint8_t addr, uint8_t n, uint8_t) {
  rx_len_ = rx_pos_ = 0;
  if (n > sizeof rx_) n = uint8_t(sizeof rx_);
  vr::Err e;
  if (held_ && addr == addr_) {
    held_ = false;
    e = bus_->write_read(addr, tx_, tx_len_, rx_, n);
  } else {
    flush_held();
    e = bus_->read(addr, rx_, n);
  }
  rx_len_ = e == vr::Err::Ok ? n : 0;
  return uint8_t(rx_len_);
}

// --- SPI
namespace {
uint8_t reverse(uint8_t b) {
  b = uint8_t((b & 0xF0) >> 4 | (b & 0x0F) << 4);
  b = uint8_t((b & 0xCC) >> 2 | (b & 0x33) << 2);
  return uint8_t((b & 0xAA) >> 1 | (b & 0x55) << 1);
}
}  // namespace

void SPIClass::transferBytes(const uint8_t* w, uint8_t* r, uint32_t n) {
  const vr::SpiMode mode = vr::SpiMode(set_.mode_ & 3);
  uint8_t chunk[64];
  while (n) {
    uint32_t k = n < sizeof chunk ? n : uint32_t(sizeof chunk);
    for (uint32_t i = 0; i < k; ++i) chunk[i] = w ? w[i] : 0xFF;
    if (set_.order_ == LSBFIRST)
      for (uint32_t i = 0; i < k; ++i) chunk[i] = reverse(chunk[i]);
    bus_->transfer(vr::kNoPin, set_.clock_, mode, chunk, k, chunk, k, true);
    if (r) {
      for (uint32_t i = 0; i < k; ++i) r[i] = set_.order_ == LSBFIRST ? reverse(chunk[i]) : chunk[i];
      r += k;
    }
    if (w) w += k;
    n -= k;
  }
}
uint8_t SPIClass::transfer(uint8_t b) {
  uint8_t r = 0;
  transferBytes(&b, &r, 1);
  return r;
}
uint16_t SPIClass::transfer16(uint16_t v) {
  uint8_t w[2] = {uint8_t(v >> 8), uint8_t(v)};
  if (set_.order_ == LSBFIRST) { w[0] = uint8_t(v); w[1] = uint8_t(v >> 8); }
  uint8_t r[2];
  transferBytes(w, r, 2);
  return set_.order_ == LSBFIRST ? uint16_t(r[1] << 8 | r[0]) : uint16_t(r[0] << 8 | r[1]);
}
void SPIClass::transfer(void* buf, size_t n) {
  transferBytes(static_cast<uint8_t*>(buf), static_cast<uint8_t*>(buf), uint32_t(n));
}

// --- setup() / loop(): the entry point of a sketch that has no VR_APP(). Weak, so VR_APP()'s own entry
// point wins; setup and loop are weak references, so a program with VR_APP() needs neither.
void setup() __attribute__((weak));
void loop() __attribute__((weak));
namespace {
[[noreturn]] void run_sketch() {
  if (!setup || !loop) vr::log::fatal("Arduino layer: no setup()/loop() and no VR_APP()");
  setup();
#if defined(ESP_PLATFORM)
  uint32_t rest = vr::millis();
#endif
  for (;;) {
    loop();
    yield();
#if defined(ESP_PLATFORM)
    // a loop() that never waits would starve the idle task on a single-core chip (task watchdog);
    // 1 ms every 100 ms lets it run
    if (vr::millis() - rest >= 100) {
      vr::delay_ms(1);
      rest = vr::millis();
    }
#endif
  }
}
}  // namespace
#if defined(VR_MODE_IOC)
extern "C" __attribute__((weak)) void vr_app_main() {
  if (!vr::detail::AutoBegin::begin_all()) vr::log::fatal("Core start failed");
  run_sketch();
}
#elif defined(ESP_PLATFORM)
extern "C" __attribute__((weak)) void app_main() {
  vr::detail::system_init();
  if (!vr::detail::AutoBegin::begin_all()) vr::log::fatal("Core start failed");
  run_sketch();
}
#elif defined(USE_HAL_DRIVER) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21)   // not the native host build: its tests have a main
extern "C" __attribute__((weak)) int main() {
  vr::detail::system_init();
  if (!vr::detail::AutoBegin::begin_all()) vr::log::fatal("Core start failed");
  run_sketch();
}
#endif
#endif
