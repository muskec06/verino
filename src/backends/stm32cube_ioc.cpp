// STM32Cube backend, CubeMX mode: CubeMX owns clocks, pins, peripheral init and IRQ handlers.
// Verino only uses the handles it generated. Same API as the stand-alone backend.
#if defined(USE_HAL_DRIVER) && defined(VR_MODE_IOC)
#include "verino.h"
#include "verino_ioc.h"   // generated from the .ioc: handle tables

namespace verino {
namespace {
GPIO_TypeDef* port(PinId id) { return reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + (id >> 4) * 0x400u); }
uint16_t mask(PinId id) { return uint16_t(1u << (id & 15)); }
struct Isr { Pin::Callback cb; void* ctx; };
Isr g_isr[16];

Err map(HAL_StatusTypeDef s) {
  return s == HAL_OK ? Err::Ok : s == HAL_TIMEOUT ? Err::Timeout : s == HAL_BUSY ? Err::Busy : Err::Nack;
}
void vlog(const char* tag, const char* fmt, va_list ap) {
  char buf[128];
  size_t n = format(buf, sizeof buf, "[%s] ", tag);
  n += vformat(buf + n, sizeof buf - n - 2, fmt, ap);
  if (n > sizeof buf - 3) n = sizeof buf - 3;
  buf[n++] = '\r'; buf[n++] = '\n';
  HAL_UART_Transmit(vr_ioc_log_uart, reinterpret_cast<uint8_t*>(buf), uint16_t(n), 100);
}
}  // namespace

uint32_t millis() { return HAL_GetTick(); }
uint32_t micros() {
  uint32_t ms = HAL_GetTick(), load = SysTick->LOAD + 1, val = SysTick->VAL;
  return ms * 1000u + (load - val) / (load / 1000u);
}
void delay_ms(uint32_t ms) { HAL_Delay(ms); }
void delay_us(uint32_t us) { uint32_t s = micros(); while (micros() - s < us) {} }

bool Pin::begin() { return true; }   // configured by MX_GPIO_Init()
void Pin::high() { port(id_)->BSRR = mask(id_); }
void Pin::low() { port(id_)->BSRR = uint32_t(mask(id_)) << 16; }
void Pin::toggle() { port(id_)->ODR ^= mask(id_); }
bool Pin::read() const { return port(id_)->IDR & mask(id_); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) {
  uint8_t n = id_ & 15;
  g_isr[n] = {cb, ctx};
  uint32_t m = 1u << n;               // EXTI line and IRQ come from CubeMX; only the edge is set here
  if (edge) { EXTI->RTSR |= m; EXTI->FTSR &= ~m; } else { EXTI->FTSR |= m; EXTI->RTSR &= ~m; }
}

Err I2c::begin() { return bus_ < vr_ioc_i2c_count ? Err::Ok : Err::Invalid; }   // MX_I2Cx_Init() did the work
Err I2c::write(uint8_t addr, const uint8_t* d, size_t n) {
  return map(HAL_I2C_Master_Transmit(vr_ioc_i2c[bus_], uint16_t(addr << 1), const_cast<uint8_t*>(d), uint16_t(n), 50));
}
Err I2c::write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  if (wn == 1) return map(HAL_I2C_Mem_Read(vr_ioc_i2c[bus_], uint16_t(addr << 1), w[0], I2C_MEMADD_SIZE_8BIT, r, uint16_t(rn), 50));
  Err e = write(addr, w, wn); if (e != Err::Ok) return e;
  return map(HAL_I2C_Master_Receive(vr_ioc_i2c[bus_], uint16_t(addr << 1), r, uint16_t(rn), 50));
}

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); va_end(ap); for (;;) {} }
}  // namespace log
namespace detail { void system_init() {} }
}  // namespace verino

// CubeMX's EXTIx_IRQHandler calls HAL_GPIO_EXTI_IRQHandler, which calls this weak callback.
extern "C" void HAL_GPIO_EXTI_Callback(uint16_t pin) {
  uint8_t n = uint8_t(__builtin_ctz(pin));
  if (verino::g_isr[n].cb) verino::g_isr[n].cb(verino::g_isr[n].ctx);
}
#endif
