// Verino Core: light Arduino-like C++17 API on ESP-IDF and STM32Cube. Apache-2.0.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <optional>
#include <type_traits>
#include "backends/rtos_kernel.h"

// VR_HAS_DAC: 1 when the chip has a DAC that vr::AnalogOut drives. ESP32, ESP32-S2 and SAM D21 have one; the
// STM32 lines with stand-alone support (F411) have none, and STM32 DACs in CubeMX mode are not wired
// to Core yet; native simulates one.
#ifndef VR_HAS_DAC
#if defined(ESP_PLATFORM)
#include "soc/soc_caps.h"
#if defined(SOC_DAC_SUPPORTED) && SOC_DAC_SUPPORTED
#define VR_HAS_DAC 1
#else
#define VR_HAS_DAC 0
#endif
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_NUMICRO)
#define VR_HAS_DAC 0
#else
#define VR_HAS_DAC 1
#endif
#endif

// VR_EXT_RAM: put a static buffer in the board's external RAM (PSRAM) when the build has it, so a large
// buffer needs no heap. ESP-IDF with CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY: ESP-IDF's EXT_RAM_BSS_ATTR
// (zero-initialised, no initialiser allowed). Elsewhere it is an ordinary static in internal RAM. Size the
// buffer from pins::EXT_RAM_BYTES, which the pin tool writes for a brief with `ext_ram: true` (0 without
// PSRAM); the tool also checks sdkconfig against the board.
//   VR_EXT_RAM static uint32_t ring[pins::EXT_RAM_BYTES ? 256 * 1024 : 4096];
#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#endif
#if defined(ESP_PLATFORM) && defined(CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY)
#include "esp_attr.h"
#define VR_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define VR_EXT_RAM
#endif
#if defined(ESP_PLATFORM) && defined(CONFIG_SPIRAM)
#include "esp_memory_utils.h"
#endif

namespace verino {

// True when p points into external RAM (PSRAM); false on chips and builds without it.
inline bool in_ext_ram(const void* p) {
#if defined(ESP_PLATFORM) && defined(CONFIG_SPIRAM)
  return esp_ptr_external_ram(p);
#else
  (void)p;
  return false;
#endif
}

uint32_t millis();     // turns over after 49.7 days: compare differences (millis() - t0 < 500), never sums
uint32_t micros();     // turns over after 71.6 minutes
uint64_t millis64();   // the same clocks without the turn, for time stamps. All chips but the ESP32 family need one call to either
uint64_t micros64();   // in 49 days to notice it
void delay_ms(uint32_t ms);
void delay_us(uint32_t us);

using PinId = uint8_t;  // STM32: port * 16 + pin; ESP32: GPIO number; native: any 0..255
// OpenDrain: low() pulls the line low, high() lets it go (the internal pull-up and any external one hold it
// high), read() returns the line. For shared lines such as 1-Wire, where set_mode() per bit is too slow.
enum PinMode : uint8_t { Output, Input, InputPullup, InputPulldown, OpenDrain };
enum class Err : uint8_t { Ok, Timeout, Nack, Busy, Invalid };

// pin.write(vr::High) reads like Arduino's digitalWrite; write() takes a bool, so these are just names for it.
inline constexpr bool High = true, Low = false;

namespace detail { template <class T> inline constexpr bool always_false = false; }
// `if (!err)` is the most common mistake with vr::Err (measured in Simora's model evaluations): Err is an enum
// class and Ok is its first value, so a bool reading would invert the meaning. Say so at compile time.
template <class E, std::enable_if_t<std::is_same_v<E, Err>, int> = 0>   // Err only, never another type
constexpr bool operator!(E) {
  static_assert(detail::always_false<E>, "vr::Err is not a bool: write `err == vr::Err::Ok` or `err != vr::Err::Ok`");
  return false;
}

namespace detail {
// Core peripherals register themselves; VR_APP() starts them before user code. No heap.
struct AutoBegin {
  AutoBegin(bool (*fn)(void*), void* obj);   // the last member of its object, which may begin right here
  static bool begin_all();
 private:
  bool (*fn_)(void*);
  void* obj_;
  AutoBegin* next_;
  static AutoBegin* head_;
  static bool started_;
};
// Callbacks without a context: a captureless lambda []{ ... } converts to a plain function pointer,
// which rides in the context slot and is called through this thunk (no heap, no extra state).
using PlainCallback = void (*)();
inline void call_plain(void* f) { reinterpret_cast<PlainCallback>(f)(); }
inline void* plain_ctx(PlainCallback cb) { return reinterpret_cast<void*>(cb); }
inline void (*plain_thunk(PlainCallback cb))(void*) { return cb ? &call_plain : nullptr; }   // null stays null
}  // namespace detail

class Pin {
 public:
  using Callback = void (*)(void*);
  Pin(PinId id, PinMode mode) : id_(id), mode_(mode), reg_(&thunk, this) {}
  Pin(const Pin&) = delete;             // registered by address in the AutoBegin list
  Pin& operator=(const Pin&) = delete;
  Err begin();                          // Err::Invalid when the chip refuses the configuration
  void high();
  void low();
  void toggle();
  void write(bool v) { v ? high() : low(); }
  bool read() const;
  void set_mode(PinMode mode) { mode_ = mode; begin(); }   // reconfigure at run time (Arduino pinMode)
  void on_falling(Callback cb, void* ctx = nullptr);
  void on_rising(Callback cb, void* ctx = nullptr);
  void on_falling(detail::PlainCallback cb) { on_falling(detail::plain_thunk(cb), detail::plain_ctx(cb)); }
  void on_rising(detail::PlainCallback cb) { on_rising(detail::plain_thunk(cb), detail::plain_ctx(cb)); }
  void on_falling(decltype(nullptr)) { on_falling(Callback{nullptr}); }   // nullptr stays unambiguous
  void on_rising(decltype(nullptr)) { on_rising(Callback{nullptr}); }
 private:
  void attach(Callback cb, void* ctx, uint8_t edge);
  static bool thunk(void* p) { return static_cast<Pin*>(p)->begin() == Err::Ok; }
  PinId id_;
  PinMode mode_;
  detail::AutoBegin reg_;
};

// Analog input, one-shot conversions. read_raw(): 12-bit (0..4095) on every chip. read_mv(): the
// pin voltage, calibrated: ESP32 with the eFuse calibration of esp_adc (12 dB attenuation, about
// 0..3100 mV), STM32 against the factory VREFINT reading (0..VDDA). ESP32: ADC2 pins return nullopt
// while Wi-Fi uses ADC2 (the pin solver warns about them). Not for interrupt context.
class AnalogIn {
 public:
  explicit AnalogIn(PinId pin) : pin_(pin), reg_(&thunk, this) {}
  AnalogIn(const AnalogIn&) = delete;
  AnalogIn& operator=(const AnalogIn&) = delete;
  Err begin();                          // fails (with a log line) on a pin without an ADC input
  std::optional<uint16_t> read_raw();
  std::optional<uint16_t> read_mv();
 private:
  static bool thunk(void* p) { return static_cast<AnalogIn*>(p)->begin() == Err::Ok; }
  PinId pin_;
  uint8_t unit_ = 0, channel_ = 0xFF;   // backend's ADC unit and channel after begin()
  detail::AutoBegin reg_;
};

// Continuous sampling of one analog pin at a fixed rate, moved into a ring by DMA: no CPU work per
// sample. read() hands out the oldest samples first and never waits; when the program reads too late,
// the oldest are lost, so read at least once per VR_ANALOG_STREAM_SAMPLES (default 256) / hz seconds.
// One stream at a time, and while it runs it owns the ADC: AnalogIn reads on that ADC fail (STM32 ADC1,
// ESP32 ADC1). Rates: STM32 1 Hz .. 1 MHz (a timer triggers ADC1; the sampling time is the longest that
// fits); ESP32 adc_continuous within the chip's range (ESP32 20 kHz .. 2 MHz, S3 / C3 611 Hz .. 83 kHz),
// ADC1 pins only; i.MX RT: not DMA but a PIT interrupt per sample (change note 0021), 1 Hz .. 240 kHz;
// nRF52840 1 Hz .. 200 kHz (SAADC with EasyDMA; samples arrive in groups of about 10 ms); NuMicro M031 1 Hz .. 1 MHz (a timer and PDMA);
// SAM D21 1 Hz .. 150 kHz (a timer, the event system and DMA channel 0).
// Raw values are 12 bit; to_mv() converts with the same calibration as AnalogIn.
class AnalogStream {
 public:
  AnalogStream(PinId pin, uint32_t hz) : pin_(pin), hz_(hz), reg_(&thunk, this) {}
  AnalogStream(const AnalogStream&) = delete;
  AnalogStream& operator=(const AnalogStream&) = delete;
  Err begin();
  size_t available();                     // samples waiting
  size_t read(uint16_t* raw, size_t n);   // up to n samples, oldest first, without waiting
  uint16_t to_mv(uint16_t raw) const;
  uint32_t hz() const { return hz_; }
 private:
  static bool thunk(void* p) { return static_cast<AnalogStream*>(p)->begin() == Err::Ok; }
  PinId pin_;
  uint32_t hz_;
  uint16_t tail_ = 0;                     // next sample to hand out (ring index)
  uint8_t channel_ = 0xFF;                // backend's ADC channel after begin()
  detail::AutoBegin reg_;
};

// PWM output. Channels on one timer share its frequency: a second Pwm with another frequency takes
// another timer the pin connects to, or fails at begin() with a log line. Duty in per mille (0 = always
// low, 1000 = always high); resolution: STM32 up to 16 bit, ESP32 LEDC up to 14 bit (fewer at high
// frequencies). STM32 stand-alone: TIM2..5 first, then TIM9..11, TIM1 last.
class Pwm {
 public:
  explicit Pwm(PinId pin, uint32_t hz = 1000) : pin_(pin), hz_(hz), reg_(&thunk, this) {}
  Pwm(const Pwm&) = delete;
  Pwm& operator=(const Pwm&) = delete;
  Err begin();                                   // starts at duty 0
  bool set_duty_permille(uint16_t permille);     // values above 1000 count as 1000
  // Moves the frequency of this Pwm's timer, duty kept. Every Pwm on the same timer moves with it (they share
  // its period: ESP32 LEDC timer, STM32 TIMx), each keeping its own duty. Err::Invalid: 0 Hz, out of range, or
  // before begin().
  Err set_hz(uint32_t hz);
  uint32_t hz() const { return hz_; }
 private:
  static bool thunk(void* p) { return static_cast<Pwm*>(p)->begin() == Err::Ok; }
  PinId pin_;
  uint32_t hz_;
  uint8_t timer_ = 0xFF, channel_ = 0xFF;   // backend's timer and channel after begin()
  uint32_t top_ = 0;                        // counts per period
  detail::AutoBegin reg_;
};

// Analog output on a DAC pin, 8 bit (ESP32: GPIO25 and GPIO26, ESP32-S2: GPIO17 and GPIO18, SAM D21: PA2). The
// range is 0 .. VDD (nominal 3300 mV, not calibrated; about 13 mV a step). On a chip without a DAC
// (STM32F411, ESP32-S3, C3, C6) a vr::AnalogOut does not compile: use vr::Pwm with an RC filter.
// write_raw() and write_mv() may be called from interrupt context (a vr::Timer callback).
class AnalogOut {
 public:
#if VR_HAS_DAC
  explicit AnalogOut(PinId pin) : pin_(pin), reg_(&thunk, this) {}
#else
  template <int NoDac = 0>
  explicit AnalogOut(PinId pin) : pin_(pin), reg_(&thunk, this) {
    static_assert(NoDac != 0, "vr::AnalogOut: this chip has no DAC (ESP32 and ESP32-S2 have one, SAM D21 too; STM32F411, "
                              "ESP32-S3, C3 and C6 do not). Use vr::Pwm with an RC low-pass filter instead.");
  }
#endif
  AnalogOut(const AnalogOut&) = delete;
  AnalogOut& operator=(const AnalogOut&) = delete;
  Err begin();                          // fails (with a log line) on a pin without a DAC channel; starts at 0
  bool write_raw(uint8_t value);        // 0 .. 255
  bool write_mv(uint16_t mv);           // rounded to the nearest step, values above 3300 mV give 255
 private:
  static bool thunk(void* p) { return static_cast<AnalogOut*>(p)->begin() == Err::Ok; }
  PinId pin_;
  uint8_t channel_ = 0xFF;              // backend's DAC channel after begin()
  detail::AutoBegin reg_;
};

// Hardware pulse counter on one pin: counts without interrupts or CPU time. 32 bit; the backend
// collects the overflows of the 16-bit hardware (ESP32 PCNT, STM32 16-bit timers: read count() at
// least once per 65 535 pulses there; TIM2/TIM5 are 32 bit and taken first). STM32: the pin must be
// channel 1 or 2 of a timer; Edge::Both only on channel 1. nRF52840: any pin, 32 bit, takes one of the four TIMERs.
// ESP32-C3 and i.MX RT have no counter here: up to 4 pins and 2 encoders count by interrupts instead.
class Counter {
 public:
  enum class Edge : uint8_t { Rising, Falling, Both };
  explicit Counter(PinId pin, Edge edge = Edge::Rising) : pin_(pin), edge_(edge), reg_(&thunk, this) {}
  Counter(const Counter&) = delete;
  Counter& operator=(const Counter&) = delete;
  Err begin();
  uint32_t count();   // pulses since begin() or reset(), wraps at 2^32
  void reset();
 private:
  static bool thunk(void* p) { return static_cast<Counter*>(p)->begin() == Err::Ok; }
  PinId pin_;
  Edge edge_;
  uint8_t unit_ = 0xFF;                 // backend's counter unit / timer
  uint32_t last_ = 0, total_ = 0;       // 16-bit hardware: last raw value, sum of the deltas
  detail::AutoBegin reg_;
};

// Quadrature encoder (A/B), every edge of both signals counted (4 counts per cycle), signed 32 bit.
// Turning the other way counts down; swap A and B to change the direction. Same hardware as Counter (16-bit
// timers: read at least once per 32 767 counts); STM32: A and B are channel 1 and 2 of one timer. nRF52840: one
// encoder (QDEC), sampled every 128 us: up to about 7800 counts a second.
class Encoder {
 public:
  Encoder(PinId a, PinId b) : a_(a), b_(b), reg_(&thunk, this) {}
  Encoder(const Encoder&) = delete;
  Encoder& operator=(const Encoder&) = delete;
  Err begin();
  int32_t position();
  void reset();
 private:
  static bool thunk(void* p) { return static_cast<Encoder*>(p)->begin() == Err::Ok; }
  PinId a_, b_;
  uint8_t unit_ = 0xFF;
  uint32_t last_ = 0;
  int32_t total_ = 0;
  detail::AutoBegin reg_;
};

// Periodic callback in interrupt context. Keep it short: set a flag, toggle a pin, read a Counter;
// no logging, bus transfers or delays there. 1 Hz .. 100 kHz. ESP32: gptimer at 1 MHz (the period is
// rounded to whole microseconds); STM32 stand-alone: a free timer, TIM9..11 first and TIM5..2 last (Pwm
// takes them the other way round), the period in timer clocks. Runs from begin(); stop() and start()
// pause and resume it (start() begins a full period). Periods missed while interrupts are off are not
// made up: the callback runs once when they are on again.
class Timer {
 public:
  using Callback = void (*)(void*);
  Timer(uint32_t hz, Callback cb, void* ctx = nullptr) : hz_(hz), cb_(cb), ctx_(ctx), reg_(&thunk, this) {}
  Timer(uint32_t hz, detail::PlainCallback cb) : Timer(hz, detail::plain_thunk(cb), detail::plain_ctx(cb)) {}
  Timer(uint32_t hz, decltype(nullptr)) : Timer(hz, Callback{nullptr}) {}
  Timer(const Timer&) = delete;
  Timer& operator=(const Timer&) = delete;
  Err begin();
  void stop();
  void start();
  uint32_t hz() const { return hz_; }
 private:
  static bool thunk(void* p) { return static_cast<Timer*>(p)->begin() == Err::Ok; }
  uint32_t hz_;
  Callback cb_;
  void* ctx_;
  uint8_t unit_ = 0xFF;   // backend's timer after begin()
  detail::AutoBegin reg_;
};

// Bus descriptors come from the generated pins.h: the peripheral number plus its pins.
// ESP32 routes any pin through the GPIO matrix; STM32 checks the pins against its AF table
// (stand-alone mode) or uses the CubeMX handle for the peripheral number (CubeMX mode).
constexpr PinId kNoPin = 0xFF;  // e.g. no MISO on a write-only display, no RX on a log port
struct I2cBus { uint8_t port; PinId sda, scl; };
struct SpiBus { uint8_t port; PinId sck, mosi, miso; };
struct UartBus { uint8_t port; PinId tx, rx; };
struct CanBus { uint8_t port; PinId tx, rx; };   // ESP32: TWAI port 0; STM32: CAN1 / CAN2 (verino_can.h)

constexpr uint32_t hz(uint32_t n) { return n; }
constexpr uint32_t khz(uint32_t n) { return n * 1000u; }
constexpr uint32_t mhz(uint32_t n) { return n * 1000000u; }

class I2c {
 public:
  explicit I2c(const I2cBus& bus, uint32_t hz = khz(400)) : bus_(bus), hz_(hz), reg_(&thunk, this) {}
  I2c(const I2c&) = delete;
  I2c& operator=(const I2c&) = delete;
  Err begin();
  Err write(uint8_t addr, const uint8_t* data, size_t n) { return traced(addr, data, n, nullptr, 0, do_write(addr, data, n)); }
  Err write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {   // wn 0: read only
    return traced(addr, w, wn, r, rn, do_write_read(addr, w, wn, r, rn));
  }
  Err read(uint8_t addr, uint8_t* r, size_t rn) { return write_read(addr, nullptr, 0, r, rn); }
  // A part that takes at most max_hz is on this bus: its driver says so in begin(). The bus only gets slower, for every part on it.
  // CubeMX mode: the bus stays as CubeMX made it, Err::Invalid when that is faster or not known (I2C units with TIMINGR).
  Err limit(uint32_t max_hz);
  uint32_t hz() const { return hz_; }
 private:
  Err do_write(uint8_t addr, const uint8_t* data, size_t n);                              // per backend
  Err do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);   // per backend
#ifdef VR_I2C_TRACE
  // Logs every transaction as "VR_I2C <replay-script line>" (src/i2c_trace.cpp), so a run on the
  // board can be replayed by the native backend. Long transactions continue on "VR_I2C+" lines.
  static Err traced(uint8_t addr, const uint8_t* w, size_t wn, const uint8_t* r, size_t rn, Err e);
#else
  static Err traced(uint8_t, const uint8_t*, size_t, const uint8_t*, size_t, Err e) { return e; }
#endif
  static bool thunk(void* p) { return static_cast<I2c*>(p)->begin() == Err::Ok; }
  I2cBus bus_;
  uint32_t hz_;
  detail::AutoBegin reg_;
};

class I2cDevice {
 public:
  constexpr I2cDevice(I2c& bus, uint8_t addr) : bus_(bus), addr_(addr) {}
  Err write(const uint8_t* data, size_t n) { return bus_.write(addr_, data, n); }
  Err write_reg(uint8_t reg, uint8_t v) { const uint8_t b[2] = {reg, v}; return bus_.write(addr_, b, 2); }
  Err write_read(const uint8_t* w, size_t wn, uint8_t* r, size_t rn) { return bus_.write_read(addr_, w, wn, r, rn); }
  Err read_reg(uint8_t reg, uint8_t* buf, size_t n) { return bus_.write_read(addr_, &reg, 1, buf, n); }
  Err read(uint8_t* buf, size_t n) { return bus_.read(addr_, buf, n); }   // no register address first
  Err limit(uint32_t max_hz) { return bus_.limit(max_hz); }               // a driver's begin(): the fastest clock its part takes
 private:
  I2c& bus_;
  uint8_t addr_;
};

enum SpiMode : uint8_t { SpiMode0, SpiMode1, SpiMode2, SpiMode3 };  // CPOL << 1 | CPHA

class Spi {
 public:
  explicit Spi(const SpiBus& bus) : bus_(bus), reg_(&thunk, this) {}
  Spi(const Spi&) = delete;
  Spi& operator=(const Spi&) = delete;
  Err begin();
  // One chip-select cycle: CS low, send w (wn bytes), then receive rn bytes into r, CS high.
  // duplex: send w and receive into r at the same time (wn == rn). CS is a plain GPIO; kNoPin leaves
  // CS to the caller (Arduino libraries drive it with digitalWrite).
  Err transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r,
               size_t rn, bool duplex = false);
  const SpiBus& bus() const { return bus_; }   // port and pins, for drivers that drive the bus themselves
 private:
  static bool thunk(void* p) { return static_cast<Spi*>(p)->begin() == Err::Ok; }
  SpiBus bus_;
  detail::AutoBegin reg_;
};

class SpiDevice {
 public:
  constexpr SpiDevice(Spi& bus, PinId cs, uint32_t hz, SpiMode mode = SpiMode0)
      : bus_(bus), cs_(cs), hz_(hz), mode_(mode) {}
  Err write(const uint8_t* data, size_t n) { return bus_.transfer(cs_, hz_, mode_, data, n, nullptr, 0); }
  Err read(uint8_t* buf, size_t n) { return bus_.transfer(cs_, hz_, mode_, nullptr, 0, buf, n); }
  Err write_read(const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
    return bus_.transfer(cs_, hz_, mode_, w, wn, r, rn);
  }
  Err exchange(const uint8_t* tx, uint8_t* rx, size_t n) {
    return bus_.transfer(cs_, hz_, mode_, tx, n, rx, n, true);
  }
 private:
  Spi& bus_;
  PinId cs_;
  uint32_t hz_;
  SpiMode mode_;
};

// Serial port with a receive buffer filled in the background (interrupt or SDK driver).
class Uart {
 public:
  explicit Uart(const UartBus& bus, uint32_t baud = 115200) : bus_(bus), baud_(baud), reg_(&thunk, this) {}
  Uart(const Uart&) = delete;
  Uart& operator=(const Uart&) = delete;
  Err begin();
  size_t write(const uint8_t* data, size_t n);
  size_t write(const char* text);
  size_t print(const char* fmt, ...);    // formatted with vr::format, at most 127 bytes per call
  // Waits until everything written has left the pin (last stop bit), e.g. before releasing an RS-485 driver.
  Err flush(uint32_t timeout_ms = 100);
  uint32_t baud() const { return baud_; }
  size_t available();
  // Up to n bytes. Waits at most timeout_ms for the n bytes; 0 returns what is buffered now.
  size_t read(uint8_t* buf, size_t n, uint32_t timeout_ms = 0);
  // Non-blocking line reader: call it again with the same buffer until it returns true; the
  // line is then in buf, terminated, without "\r\n". Longer lines are cut to n - 1 characters.
  bool read_line(char* buf, size_t n, uint32_t timeout_ms = 0);
 private:
  static bool thunk(void* p) { return static_cast<Uart*>(p)->begin() == Err::Ok; }
  UartBus bus_;
  uint32_t baud_;
  uint16_t line_len_ = 0;
  detail::AutoBegin reg_;
};

// Periodic check without blocking: if (every) { ... }
// Holds off interrupts while the object lives, so data shared with an interrupt can be read
// or changed in several steps. ESP32: a spinlock critical section (also excludes the other
// core); STM32: PRIMASK. Nests. Keep it short: no bus calls, no delays, no logging inside.
// vr::micros() and vr::delay_us() stay correct inside and after (single-wire drivers time bits with them) as long as
// micros() is read at least every 0.5 ms.
class NoIrq {
 public:
  NoIrq();
  ~NoIrq();
  NoIrq(const NoIrq&) = delete;
  NoIrq& operator=(const NoIrq&) = delete;
 private:
  uint32_t state_;
};

class Every {
 public:
  constexpr explicit Every(uint32_t period_ms) : period_(period_ms), last_(0) {}
  // Periods are counted from the previous due time, not from the late check, so the average rate is exact
  // (a check 3 ms late does not move later periods). More than one period behind: start again from now
  // (no burst of catch-up calls).
  explicit operator bool() {
    uint32_t now = millis();
    if (now - last_ < period_) return false;
    last_ += period_;
    if (now - last_ >= period_) last_ = now;
    return true;
  }
 private:
  uint32_t period_, last_;
};

// Small formatter: %d %i %u %x %X %c %s %% and %.Nf (float, N <= 6), optional width and zero
// padding. No heap, no newlib printf. Returns the untruncated length, like snprintf.
size_t vformat(char* out, size_t n, const char* fmt, va_list ap);
size_t format(char* out, size_t n, const char* fmt, ...);

namespace log {
void info(const char* fmt, ...);
void warn(const char* fmt, ...);
void error(const char* fmt, ...);
[[noreturn]] void fatal(const char* fmt, ...);
}  // namespace log

// Machine-readable result line for test rigs, emulators and the verino skill's upload step:
// "VR_SELFTEST <name> PASS|FAIL". vr::begin() writes one per driver. -DVR_SELFTEST=0 drops them.
#ifndef VR_SELFTEST
#define VR_SELFTEST 1
#endif
inline void selftest(const char* name, bool ok) {
#if VR_SELFTEST
  log::info("VR_SELFTEST %s %s", name, ok ? "PASS" : "FAIL");
#else
  (void)name;
  (void)ok;
#endif
}

namespace detail {
template <class T>
bool begin_one(T& t) {
  bool ok = t.begin();
  selftest(T::kName, ok);
  if (!ok) log::error("%s failed to start", T::kName);
  return ok;
}
}  // namespace detail

// Start drivers together: if (!vr::begin(oled, env)) ...  Every driver is started even after a
// failure; each failing one is logged by name.
template <class... D>
bool begin(D&... d) {
  static_assert(sizeof...(D) > 0, "vr::begin needs at least one driver");
  bool ok = true;
  ((ok = detail::begin_one(d) && ok), ...);
  return ok;
}

namespace detail {
void system_init();
[[noreturn]] void run_as_task(void (*app)());   // starts FreeRTOS (builds with VR_RTOS_KERNEL only)
}
}  // namespace verino

#if defined(ESP_PLATFORM)
#include "backends/espidf_adc.ipp"   // only programs that use AnalogIn or AnalogStream link ESP-IDF's ADC driver
#endif

namespace vr = verino;

#if defined(VR_MODE_IOC)
// CubeMX mode: main.c (generated) has already run HAL_Init, SystemClock_Config and MX_*_Init,
// then calls vr_app_main() from USER CODE 2, or with FreeRTOS from the default task (USER CODE 5).
#define VR_APP()                                    \
  static void vr_user_main();                       \
  extern "C" void vr_app_main() {                   \
    if (!::verino::detail::AutoBegin::begin_all())  \
      ::verino::log::fatal("Core start failed");   \
    vr_user_main();                                 \
    for (;;) ::verino::delay_ms(1000);              \
  }                                                 \
  static void vr_user_main()
#elif defined(ESP_PLATFORM)
#define VR_APP()                                   \
  void vr_app_main();                              \
  extern "C" void app_main() {                     \
    ::verino::detail::system_init();               \
    if (!::verino::detail::AutoBegin::begin_all())   \
      ::verino::log::fatal("Core start failed");    \
    vr_app_main();                                 \
  }    \
  void vr_app_main()
#elif VR_RTOS_KERNEL
// The app is a FreeRTOS task, as on ESP32; Verino's objects begin inside it because the kernel's locks need a running scheduler.
#define VR_APP()                                   \
  void vr_app_main();                              \
  extern "C" int main() {                          \
    ::verino::detail::system_init();               \
    ::verino::detail::run_as_task([] {             \
      if (!::verino::detail::AutoBegin::begin_all()) \
        ::verino::log::fatal("Core start failed"); \
      vr_app_main();                               \
    });                                            \
  }                                                \
  void vr_app_main()
#else
#define VR_APP()                                   \
  void vr_app_main();                              \
  extern "C" int main() {                          \
    ::verino::detail::system_init();               \
    if (!::verino::detail::AutoBegin::begin_all()) \
      ::verino::log::fatal("Core start failed");  \
    vr_app_main();                                 \
    for (;;) {}                                    \
  }                                                \
  void vr_app_main()
#endif
