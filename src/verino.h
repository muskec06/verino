// Verino Core: light Arduino-like C++17 API on ESP-IDF and STM32Cube. Apache-2.0.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <optional>

namespace verino {

uint32_t millis();
uint32_t micros();
void delay_ms(uint32_t ms);
void delay_us(uint32_t us);

using PinId = uint8_t;  // STM32: port * 16 + pin; ESP32: GPIO number; native: any 0..255
enum PinMode : uint8_t { Output, Input, InputPullup, InputPulldown };
enum class Err : uint8_t { Ok, Timeout, Nack, Busy, Invalid };

namespace detail {
// Core peripherals register themselves; VR_APP() starts them before user code. No heap.
struct AutoBegin {
  AutoBegin(bool (*fn)(void*), void* obj) : fn_(fn), obj_(obj), next_(head_) { head_ = this; }
  static bool begin_all();
 private:
  bool (*fn_)(void*);
  void* obj_;
  AutoBegin* next_;
  static AutoBegin* head_;
};
}  // namespace detail

class Pin {
 public:
  using Callback = void (*)(void*);
  Pin(PinId id, PinMode mode) : id_(id), mode_(mode), reg_(&thunk, this) {}
  Pin(const Pin&) = delete;             // registered by address in the AutoBegin list
  Pin& operator=(const Pin&) = delete;
  bool begin();
  void high();
  void low();
  void toggle();
  void write(bool v) { v ? high() : low(); }
  bool read() const;
  void on_falling(Callback cb, void* ctx = nullptr);
  void on_rising(Callback cb, void* ctx = nullptr);
 private:
  void attach(Callback cb, void* ctx, uint8_t edge);
  static bool thunk(void* p) { return static_cast<Pin*>(p)->begin(); }
  PinId id_;
  PinMode mode_;
  detail::AutoBegin reg_;
};

class I2c {
 public:
  explicit I2c(uint8_t bus, uint32_t hz = 400000) : bus_(bus), hz_(hz), reg_(&thunk, this) {}
  I2c(const I2c&) = delete;
  I2c& operator=(const I2c&) = delete;
  Err begin();
  Err write(uint8_t addr, const uint8_t* data, size_t n);
  Err write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);
 private:
  static bool thunk(void* p) { return static_cast<I2c*>(p)->begin() == Err::Ok; }
  uint8_t bus_;
  uint32_t hz_;
  detail::AutoBegin reg_;
};

class I2cDevice {
 public:
  constexpr I2cDevice(I2c& bus, uint8_t addr) : bus_(bus), addr_(addr) {}
  Err write(const uint8_t* data, size_t n) { return bus_.write(addr_, data, n); }
  Err write_reg(uint8_t reg, uint8_t v) { uint8_t b[2] = {reg, v}; return bus_.write(addr_, b, 2); }
  Err read_reg(uint8_t reg, uint8_t* buf, size_t n) { return bus_.write_read(addr_, &reg, 1, buf, n); }
 private:
  I2c& bus_;
  uint8_t addr_;
};

// Periodic check without blocking: if (every) { ... }
class Every {
 public:
  constexpr explicit Every(uint32_t period_ms) : period_(period_ms), last_(0) {}
  explicit operator bool() {
    uint32_t now = millis();
    if (now - last_ < period_) return false;
    last_ = now;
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
void error(const char* fmt, ...);
[[noreturn]] void fatal(const char* fmt, ...);
}  // namespace log

// Start drivers together: if (!vr::begin(oled, env)) ...  Logs the name of each driver that fails.
template <class... D>
bool begin(D&... d) {
  static_assert(sizeof...(D) > 0, "vr::begin needs at least one driver");
  bool ok = true;
  ((d.begin() ? void() : (log::error("%s failed to start", D::kName), ok = false, void())), ...);
  return ok;
}

namespace detail { void system_init(); }
}  // namespace verino

namespace vr = verino;

#if defined(VR_MODE_IOC)
// CubeMX mode: main.c (generated) has already run HAL_Init, SystemClock_Config and MX_*_Init,
// then calls vr_app_main() from USER CODE BEGIN 2.
#define VR_APP()                                    \
  static void vr_user_main();                       \
  extern "C" void vr_app_main() {                   \
    if (!::verino::detail::AutoBegin::begin_all())  \
      ::verino::log::fatal("Core start failed");   \
    vr_user_main();                                 \
    for (;;) {}                                     \
  }                                                 \
  static void vr_user_main()
#elif defined(ESP_PLATFORM)
#define VR_APP()                                   \
  void vr_app_main();                              \
  extern "C" void app_main() {                     \
    if (!::verino::detail::AutoBegin::begin_all())   \
      ::verino::log::fatal("Core start failed");    \
    vr_app_main();                                 \
  }    \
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
