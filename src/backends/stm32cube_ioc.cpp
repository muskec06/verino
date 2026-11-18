// STM32Cube backend, CubeMX mode: CubeMX owns clocks, pins, peripheral init and IRQ handlers.
// Verino only uses the handles it generated. Same API as the stand-alone backend. Apache-2.0.
//
// Contract with the generated verino_ioc.h / verino_ioc.c (tools/ioc.py, task A-05). Tables are
// indexed by the peripheral number that pins.h puts in the bus descriptor (I2C1 -> [1]); an
// entry is NULL when CubeMX did not enable that peripheral:
//   I2C_HandleTypeDef*  const vr_ioc_i2c[VR_IOC_I2C_MAX];
//   SPI_HandleTypeDef*  const vr_ioc_spi[VR_IOC_SPI_MAX];    (only with HAL_SPI_MODULE_ENABLED)
//   UART_HandleTypeDef* const vr_ioc_uart[VR_IOC_UART_MAX];  (USARTn and UARTn share numbers)
//   UART_HandleTypeDef* const vr_ioc_log_uart;               (NULL: no log output)
// Uart receive uses HAL_UART_Receive_IT and defines HAL_UART_RxCpltCallback; the CubeMX
// project must enable the USART global interrupt (NVIC) for ports that receive.
#if defined(USE_HAL_DRIVER) && defined(VR_MODE_IOC)
#include "verino.h"
#include "verino_ioc.h"

namespace verino {
namespace {
constexpr uint32_t kBusTimeoutMs = 50;
GPIO_TypeDef* port(PinId id) { return reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + (id >> 4) * 0x400u); }
uint16_t mask(PinId id) { return uint16_t(1u << (id & 15)); }
struct Isr { Pin::Callback cb; void* ctx; };
Isr g_isr[16];

Err map(HAL_StatusTypeDef s) {
  return s == HAL_OK ? Err::Ok : s == HAL_TIMEOUT ? Err::Timeout : s == HAL_BUSY ? Err::Busy : Err::Nack;
}
I2C_HandleTypeDef* i2c(uint8_t n) { return n < VR_IOC_I2C_MAX ? vr_ioc_i2c[n] : nullptr; }
UART_HandleTypeDef* uart(uint8_t n) { return n < VR_IOC_UART_MAX ? vr_ioc_uart[n] : nullptr; }

void vlog(const char* tag, const char* fmt, va_list ap) {
  if (!vr_ioc_log_uart) return;
  char buf[128];
  size_t n = format(buf, sizeof buf, "[%s] ", tag);
  n += vformat(buf + n, sizeof buf - n - 2, fmt, ap);
  if (n > sizeof buf - 3) n = sizeof buf - 3;
  buf[n++] = '\r'; buf[n++] = '\n';
  HAL_UART_Transmit(vr_ioc_log_uart, reinterpret_cast<uint8_t*>(buf), uint16_t(n), 100);
}

// Receive ring per UART that a vr::Uart started; filled one byte at a time by the HAL callback.
struct Ring { volatile uint8_t buf[128]; volatile uint8_t head, tail; uint8_t byte; };
Ring* g_ring[VR_IOC_UART_MAX];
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

Err I2c::begin() { return i2c(bus_.port) ? Err::Ok : Err::Invalid; }   // MX_I2Cx_Init() did the work
Err I2c::write(uint8_t addr, const uint8_t* d, size_t n) {
  I2C_HandleTypeDef* h = i2c(bus_.port);
  if (!h) return Err::Invalid;
  return map(HAL_I2C_Master_Transmit(h, uint16_t(addr << 1), const_cast<uint8_t*>(d), uint16_t(n), kBusTimeoutMs));
}
Err I2c::write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  I2C_HandleTypeDef* h = i2c(bus_.port);
  if (!h) return Err::Invalid;
  if (wn == 1)
    return map(HAL_I2C_Mem_Read(h, uint16_t(addr << 1), w[0], I2C_MEMADD_SIZE_8BIT, r, uint16_t(rn), kBusTimeoutMs));
  Err e = write(addr, w, wn);
  if (e != Err::Ok) return e;
  return map(HAL_I2C_Master_Receive(h, uint16_t(addr << 1), r, uint16_t(rn), kBusTimeoutMs));
}

#if defined(HAL_SPI_MODULE_ENABLED)
namespace {
SPI_HandleTypeDef* spi(uint8_t n) { return n < VR_IOC_SPI_MAX ? vr_ioc_spi[n] : nullptr; }
// CubeMX fixed the prescaler for one clock; a device asking for another mode or a slower
// clock reconfigures CPOL/CPHA/BR in CR1 (the clock never goes above the CubeMX setting).
void spi_setup(SPI_HandleTypeDef* h, uint32_t hz, SpiMode mode) {
  uint32_t pclk = (h->Instance == SPI2 || h->Instance == SPI3) ? HAL_RCC_GetPCLK1Freq() : HAL_RCC_GetPCLK2Freq();
  uint32_t base = (h->Init.BaudRatePrescaler >> SPI_CR1_BR_Pos) & 7, br = base;
  while (br < 7 && (pclk >> (br + 1)) > hz) ++br;
  uint32_t cr1 = h->Instance->CR1 & ~(SPI_CR1_BR | SPI_CR1_CPOL | SPI_CR1_CPHA | SPI_CR1_SPE);
  cr1 |= br << SPI_CR1_BR_Pos | (mode & 2 ? SPI_CR1_CPOL : 0) | (mode & 1 ? SPI_CR1_CPHA : 0);
  if ((h->Instance->CR1 & ~SPI_CR1_SPE) != cr1) {
    h->Instance->CR1 &= ~SPI_CR1_SPE;
    h->Instance->CR1 = cr1;
  }
}
}  // namespace
Err Spi::begin() { return spi(bus_.port) ? Err::Ok : Err::Invalid; }
Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r,
                  size_t rn, bool duplex) {
  SPI_HandleTypeDef* h = spi(bus_.port);
  if (!h || (duplex && wn != rn)) return Err::Invalid;
  spi_setup(h, hz, mode);   // CS pins are GPIO outputs from CubeMX (label them in the .ioc)
  Err e = Err::Ok;
  port(cs)->BSRR = uint32_t(mask(cs)) << 16;
  if (duplex) {
    e = map(HAL_SPI_TransmitReceive(h, const_cast<uint8_t*>(w), r, uint16_t(wn), kBusTimeoutMs));
  } else {
    if (wn) e = map(HAL_SPI_Transmit(h, const_cast<uint8_t*>(w), uint16_t(wn), kBusTimeoutMs));
    if (e == Err::Ok && rn) e = map(HAL_SPI_Receive(h, r, uint16_t(rn), kBusTimeoutMs));
  }
  port(cs)->BSRR = mask(cs);
  return e;
}
#else
Err Spi::begin() { return Err::Invalid; }
Err Spi::transfer(PinId, uint32_t, SpiMode, const uint8_t*, size_t, uint8_t*, size_t, bool) { return Err::Invalid; }
#endif

Err Uart::begin() {
  UART_HandleTypeDef* h = uart(bus_.port);
  if (!h) return Err::Invalid;
  if (bus_.rx == kNoPin || g_ring[bus_.port]) return Err::Ok;
  static Ring rings[VR_IOC_UART_MAX];
  Ring* r = &rings[bus_.port];
  g_ring[bus_.port] = r;
  return map(HAL_UART_Receive_IT(h, &r->byte, 1));
}
size_t Uart::write(const uint8_t* d, size_t n) {
  UART_HandleTypeDef* h = uart(bus_.port);
  if (!h) return 0;
  uint32_t ms = uint32_t(n * 10000u / (baud_ ? baud_ : 1)) + 10;
  return HAL_UART_Transmit(h, const_cast<uint8_t*>(d), uint16_t(n), ms) == HAL_OK ? n : 0;
}
size_t Uart::available() {
  Ring* r = bus_.port < VR_IOC_UART_MAX ? g_ring[bus_.port] : nullptr;
  return r ? (r->head + sizeof r->buf - r->tail) % sizeof r->buf : 0;
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  Ring* r = bus_.port < VR_IOC_UART_MAX ? g_ring[bus_.port] : nullptr;
  if (!r) return 0;
  uint32_t start = HAL_GetTick();
  size_t k = 0;
  while (k < n) {
    if (r->tail != r->head) {
      buf[k++] = r->buf[r->tail];
      r->tail = uint8_t((r->tail + 1) % sizeof r->buf);
    } else if (HAL_GetTick() - start >= timeout_ms) {
      break;
    }
  }
  return k;
}

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); va_end(ap); for (;;) {} }
}  // namespace log
namespace detail { void system_init() {} }
namespace detail_irq {
void exti(uint16_t pin) {
  uint8_t n = uint8_t(__builtin_ctz(pin));
  if (g_isr[n].cb) g_isr[n].cb(g_isr[n].ctx);
}
void uart_rx(UART_HandleTypeDef* h) {
  for (uint8_t n = 0; n < VR_IOC_UART_MAX; ++n) {
    Ring* r = g_ring[n];
    if (vr_ioc_uart[n] != h || !r) continue;
    uint8_t next = uint8_t((r->head + 1) % sizeof r->buf);
    if (next != r->tail) { r->buf[r->head] = r->byte; r->head = next; }  // full: drop the byte
    HAL_UART_Receive_IT(h, &r->byte, 1);
    return;
  }
}
}  // namespace detail_irq
}  // namespace verino

// CubeMX's EXTIx_IRQHandler calls HAL_GPIO_EXTI_IRQHandler, which calls this weak callback.
extern "C" void HAL_GPIO_EXTI_Callback(uint16_t pin) { verino::detail_irq::exti(pin); }
extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef* h) { verino::detail_irq::uart_rx(h); }
#endif
