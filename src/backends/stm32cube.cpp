// STM32Cube backend, stand-alone mode: Verino sets up clocks, pins and peripherals itself.
// Phase A boards only (STM32F411: BlackPill F411CE, Nucleo-F411RE); other chips use CubeMX
// mode (custom_verino_pins = ioc). Pins are checked against the generated AF table. Apache-2.0.
#if defined(USE_HAL_DRIVER) && !defined(VR_MODE_IOC)
#include "verino.h"
#include "stm32f4xx_hal.h"
#include "stm32_af_f411.h"

// Console for vr::log: USART1 on PA9/PA10 by default. Nucleo boards use the ST-Link VCP
// (USART2): -DVR_LOG_UART_PORT=2 (PA2/PA3).
#ifndef VR_LOG_UART_PORT
#define VR_LOG_UART_PORT 1
#endif

extern "C" void SysTick_Handler(void) { HAL_IncTick(); }

namespace verino {
namespace {
constexpr uint32_t kBusTimeoutMs = 50;
constexpr PinId pa(int n) { return PinId(n); }

GPIO_TypeDef* port(PinId id) { return reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + (id >> 4) * 0x400u); }
uint16_t mask(PinId id) { return uint16_t(1u << (id & 15)); }
void clock_on(PinId id) { RCC->AHB1ENR |= 1u << (id >> 4); (void)RCC->AHB1ENR; }

Err map(HAL_StatusTypeDef s) {
  return s == HAL_OK ? Err::Ok : s == HAL_TIMEOUT ? Err::Timeout : s == HAL_BUSY ? Err::Busy : Err::Nack;
}

// Routes pin to peripheral kind/num/slot; false (and a log line) when the chip cannot.
bool route(uint8_t kind, uint8_t num, uint8_t slot, PinId pin, bool open_drain) {
  if (pin == kNoPin) return true;
  for (const stm32::Af& a : stm32::kAf) {
    if (a.kind == kind && a.num == num && a.slot == slot && a.pin == pin) {
      clock_on(pin);
      GPIO_InitTypeDef g{};
      g.Pin = mask(pin);
      g.Mode = open_drain ? GPIO_MODE_AF_OD : GPIO_MODE_AF_PP;
      g.Pull = open_drain ? GPIO_PULLUP : GPIO_NOPULL;
      g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
      g.Alternate = a.af;
      HAL_GPIO_Init(port(pin), &g);
      return true;
    }
  }
  static const char* const kKind[] = {"", "I2C", "SPI", "USART"};
  log::error("%s%u cannot use pin P%c%u", kKind[kind], num, char('A' + (pin >> 4)), pin & 15u);
  return false;
}

void cs_output(PinId cs) {
  clock_on(cs);
  port(cs)->BSRR = mask(cs);  // idle high before switching to output
  GPIO_InitTypeDef g{};
  g.Pin = mask(cs);
  g.Mode = GPIO_MODE_OUTPUT_PP;
  g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(port(cs), &g);
}

// --- I2C1..3 ---
I2C_HandleTypeDef g_i2c[3];
I2C_TypeDef* const kI2c[3] = {I2C1, I2C2, I2C3};
void i2c_clock(uint8_t n) {
  if (n == 1) __HAL_RCC_I2C1_CLK_ENABLE();
  if (n == 2) __HAL_RCC_I2C2_CLK_ENABLE();
  if (n == 3) __HAL_RCC_I2C3_CLK_ENABLE();
}
I2C_HandleTypeDef* i2c(uint8_t n) { return n >= 1 && n <= 3 && g_i2c[n - 1].Instance ? &g_i2c[n - 1] : nullptr; }

// --- SPI1..5 (SPI1/4/5 on APB2, SPI2/3 on APB1) ---
struct SpiPort { SPI_HandleTypeDef h; uint32_t hz; uint8_t mode; };
SpiPort g_spi[5];
SPI_TypeDef* spi_instance(uint8_t n) {
  switch (n) {
    case 1: return SPI1;
    case 2: return SPI2;
    case 3: return SPI3;
#if defined(SPI4)
    case 4: return SPI4;
#endif
#if defined(SPI5)
    case 5: return SPI5;
#endif
    default: return nullptr;
  }
}
void spi_clock(uint8_t n) {
  if (n == 1) __HAL_RCC_SPI1_CLK_ENABLE();
  if (n == 2) __HAL_RCC_SPI2_CLK_ENABLE();
  if (n == 3) __HAL_RCC_SPI3_CLK_ENABLE();
#if defined(SPI4)
  if (n == 4) __HAL_RCC_SPI4_CLK_ENABLE();
#endif
#if defined(SPI5)
  if (n == 5) __HAL_RCC_SPI5_CLK_ENABLE();
#endif
}
// Highest clock not above hz: prescaler 2..256.
uint32_t spi_prescaler(uint8_t n, uint32_t hz) {
  uint32_t pclk = (n == 2 || n == 3) ? HAL_RCC_GetPCLK1Freq() : HAL_RCC_GetPCLK2Freq();
  uint32_t br = 0;
  while (br < 7 && (pclk >> (br + 1)) > hz) ++br;
  return br << SPI_CR1_BR_Pos;
}
Err spi_configure(uint8_t n, uint32_t hz, uint8_t mode) {
  SpiPort& p = g_spi[n - 1];
  if (p.h.Instance && p.hz == hz && p.mode == mode) return Err::Ok;
  p.h.Instance = spi_instance(n);
  p.h.Init.Mode = SPI_MODE_MASTER;
  p.h.Init.Direction = SPI_DIRECTION_2LINES;
  p.h.Init.DataSize = SPI_DATASIZE_8BIT;
  p.h.Init.CLKPolarity = mode & 2 ? SPI_POLARITY_HIGH : SPI_POLARITY_LOW;
  p.h.Init.CLKPhase = mode & 1 ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
  p.h.Init.NSS = SPI_NSS_SOFT;
  p.h.Init.BaudRatePrescaler = spi_prescaler(n, hz);
  p.h.Init.FirstBit = SPI_FIRSTBIT_MSB;
  p.h.Init.TIMode = SPI_TIMODE_DISABLE;
  p.h.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  Err e = map(HAL_SPI_Init(&p.h));
  p.hz = e == Err::Ok ? hz : 0;
  p.mode = mode;
  return e;
}

// --- USART1, 2, 6. The receive ring exists only when a vr::Uart with RX is started, so the
// log console (TX only) costs no RX buffer. ---
UART_HandleTypeDef g_uart[3];
uint8_t g_uart_mode[3];  // 0 closed, else UART_MODE_*
struct Ring { volatile uint8_t buf[128]; volatile uint8_t head, tail; };
Ring* volatile g_ring[3];
int uart_slot(uint8_t n) { return n == 1 ? 0 : n == 2 ? 1 : n == 6 ? 2 : -1; }

Err uart_open(uint8_t n, PinId tx, PinId rx, uint32_t baud) {
  int s = uart_slot(n);
  if (s < 0) return Err::Invalid;
  uint8_t want = uint8_t((tx != kNoPin ? UART_MODE_TX : 0) | (rx != kNoPin ? UART_MODE_RX : 0));
  if ((g_uart_mode[s] & want) == want && g_uart_mode[s]) return Err::Ok;
  if (n == 1) __HAL_RCC_USART1_CLK_ENABLE();
  if (n == 2) __HAL_RCC_USART2_CLK_ENABLE();
  if (n == 6) __HAL_RCC_USART6_CLK_ENABLE();
  if (!route(3, n, 0, tx, false) || !route(3, n, 1, rx, false)) return Err::Invalid;
  UART_HandleTypeDef& h = g_uart[s];
  h.Instance = n == 1 ? USART1 : n == 2 ? USART2 : USART6;
  h.Init.BaudRate = baud;
  h.Init.WordLength = UART_WORDLENGTH_8B;
  h.Init.StopBits = UART_STOPBITS_1;
  h.Init.Parity = UART_PARITY_NONE;
  h.Init.Mode = want | g_uart_mode[s];
  h.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  h.Init.OverSampling = UART_OVERSAMPLING_16;
  Err e = map(HAL_UART_Init(&h));
  if (e == Err::Ok) g_uart_mode[s] = uint8_t(h.Init.Mode);
  return e;
}

void uart_irq(int s) {
  USART_TypeDef* u = g_uart[s].Instance;
  Ring* r = g_ring[s];
  if (!u || !r) return;
  if (u->SR & (USART_SR_RXNE | USART_SR_ORE)) {
    uint8_t c = uint8_t(u->DR);  // reading DR also clears ORE
    uint8_t next = uint8_t((r->head + 1) % sizeof r->buf);
    if (next != r->tail) { r->buf[r->head] = c; r->head = next; }  // full: drop the byte
  }
}

void log_write(const char* s, size_t n) {
  constexpr uint8_t kPort = VR_LOG_UART_PORT;
  constexpr PinId tx = kPort == 2 ? pa(2) : kPort == 6 ? pa(11) : pa(9);
  constexpr PinId rx = kPort == 2 ? pa(3) : kPort == 6 ? pa(12) : pa(10);
  (void)rx;  // the console only transmits
  if (uart_open(kPort, tx, kNoPin, 115200) != Err::Ok) return;
  HAL_UART_Transmit(&g_uart[uart_slot(kPort)], (uint8_t*)s, uint16_t(n), 100);
}

void vlog(const char* tag, const char* fmt, va_list ap) {
  char buf[128];
  size_t n = format(buf, sizeof buf, "[%s] ", tag);
  n += vformat(buf + n, sizeof buf - n - 2, fmt, ap);
  if (n > sizeof buf - 3) n = sizeof buf - 3;
  buf[n++] = '\r';
  buf[n++] = '\n';
  log_write(buf, n);
}
}  // namespace

uint32_t millis() { return HAL_GetTick(); }
uint32_t micros() {
  uint32_t ms = HAL_GetTick(), load = SysTick->LOAD + 1, val = SysTick->VAL;
  return ms * 1000u + (load - val) / (load / 1000u);
}
void delay_ms(uint32_t ms) { HAL_Delay(ms); }
void delay_us(uint32_t us) { uint32_t s = micros(); while (micros() - s < us) {} }

bool Pin::begin() {
  clock_on(id_);
  GPIO_InitTypeDef g{}; g.Pin = mask(id_);
  g.Mode = mode_ == Output ? GPIO_MODE_OUTPUT_PP : GPIO_MODE_INPUT;
  g.Pull = mode_ == InputPullup ? GPIO_PULLUP : mode_ == InputPulldown ? GPIO_PULLDOWN : GPIO_NOPULL;
  HAL_GPIO_Init(port(id_), &g);
  return true;
}
void Pin::high() { port(id_)->BSRR = mask(id_); }
void Pin::low() { port(id_)->BSRR = uint32_t(mask(id_)) << 16; }
void Pin::toggle() { port(id_)->ODR ^= mask(id_); }
bool Pin::read() const { return port(id_)->IDR & mask(id_); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }

namespace { struct Isr { Pin::Callback cb; void* ctx; }; Isr g_isr[16]; }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) {
  uint8_t n = id_ & 15;
  g_isr[n] = {cb, ctx};
  GPIO_InitTypeDef g{}; g.Pin = mask(id_); g.Mode = edge ? GPIO_MODE_IT_RISING : GPIO_MODE_IT_FALLING;
  g.Pull = mode_ == InputPullup ? GPIO_PULLUP : GPIO_NOPULL;
  __HAL_RCC_SYSCFG_CLK_ENABLE(); HAL_GPIO_Init(port(id_), &g);
  IRQn_Type irq = n < 5 ? IRQn_Type(EXTI0_IRQn + n) : n < 10 ? EXTI9_5_IRQn : EXTI15_10_IRQn;
  HAL_NVIC_SetPriority(irq, 5, 0); HAL_NVIC_EnableIRQ(irq);
}

Err I2c::begin() {
  uint8_t n = bus_.port;
  if (n < 1 || n > 3) return Err::Invalid;
  if (i2c(n)) return Err::Ok;
  i2c_clock(n);
  if (!route(1, n, 0, bus_.sda, true) || !route(1, n, 1, bus_.scl, true)) return Err::Invalid;
  I2C_HandleTypeDef& h = g_i2c[n - 1];
  h.Instance = kI2c[n - 1];
  h.Init.ClockSpeed = hz_;
  h.Init.DutyCycle = I2C_DUTYCYCLE_2;
  h.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  Err e = map(HAL_I2C_Init(&h));
  if (e != Err::Ok) h.Instance = nullptr;
  return e;
}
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

Err Spi::begin() {
  uint8_t n = bus_.port;
  if (!spi_instance(n)) return Err::Invalid;
  spi_clock(n);
  if (!route(2, n, 0, bus_.sck, false) || !route(2, n, 1, bus_.mosi, false) ||
      !route(2, n, 2, bus_.miso, false))
    return Err::Invalid;
  return spi_configure(n, mhz(1), SpiMode0);
}
Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r,
                  size_t rn, bool duplex) {
  uint8_t n = bus_.port;
  if (!spi_instance(n) || (duplex && wn != rn)) return Err::Invalid;
  Err e = spi_configure(n, hz, mode);
  if (e != Err::Ok) return e;
  static uint8_t cs_ready[8][2];  // one bit per pin: ports A..H
  uint8_t& bits = cs_ready[cs >> 4 & 7][(cs >> 3) & 1];
  if (!(bits >> (cs & 7) & 1)) { cs_output(cs); bits |= uint8_t(1u << (cs & 7)); }
  SPI_HandleTypeDef* h = &g_spi[n - 1].h;
  port(cs)->BSRR = uint32_t(mask(cs)) << 16;  // CS low
  if (duplex) {
    e = map(HAL_SPI_TransmitReceive(h, const_cast<uint8_t*>(w), r, uint16_t(wn), kBusTimeoutMs));
  } else {
    if (wn) e = map(HAL_SPI_Transmit(h, const_cast<uint8_t*>(w), uint16_t(wn), kBusTimeoutMs));
    if (e == Err::Ok && rn) e = map(HAL_SPI_Receive(h, r, uint16_t(rn), kBusTimeoutMs));
  }
  port(cs)->BSRR = mask(cs);  // CS high
  return e;
}

Err Uart::begin() {
  Err e = uart_open(bus_.port, bus_.tx, bus_.rx, baud_);
  int s = uart_slot(bus_.port);
  if (e != Err::Ok || bus_.rx == kNoPin || g_ring[s]) return e;
  static Ring rings[3];
  g_ring[s] = &rings[s];
  IRQn_Type irq = bus_.port == 1 ? USART1_IRQn : bus_.port == 2 ? USART2_IRQn : USART6_IRQn;
  HAL_NVIC_SetPriority(irq, 6, 0);
  HAL_NVIC_EnableIRQ(irq);
  __HAL_UART_ENABLE_IT(&g_uart[s], UART_IT_RXNE);
  return Err::Ok;
}
size_t Uart::write(const uint8_t* d, size_t n) {
  int s = uart_slot(bus_.port);
  if (s < 0 || !(g_uart_mode[s] & UART_MODE_TX)) return 0;
  // Bounded wait: about 10 bit times per byte plus a margin.
  uint32_t ms = uint32_t(n * 10000u / (baud_ ? baud_ : 1)) + 10;
  return HAL_UART_Transmit(&g_uart[s], const_cast<uint8_t*>(d), uint16_t(n), ms) == HAL_OK ? n : 0;
}
size_t Uart::available() {
  int s = uart_slot(bus_.port);
  Ring* r = s < 0 ? nullptr : g_ring[s];
  return r ? (r->head + sizeof r->buf - r->tail) % sizeof r->buf : 0;
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  int s = uart_slot(bus_.port);
  Ring* r = s < 0 ? nullptr : g_ring[s];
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

namespace detail {
void system_init() {
  HAL_Init();
  RCC_OscInitTypeDef o{}; RCC_ClkInitTypeDef c{};
  __HAL_RCC_PWR_CLK_ENABLE(); __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  o.OscillatorType = RCC_OSCILLATORTYPE_HSE; o.HSEState = RCC_HSE_ON; o.PLL.PLLState = RCC_PLL_ON;
  o.PLL.PLLSource = RCC_PLLSOURCE_HSE; o.PLL.PLLM = 25; o.PLL.PLLN = 200; o.PLL.PLLP = RCC_PLLP_DIV2; o.PLL.PLLQ = 4;
  HAL_RCC_OscConfig(&o);
  c.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  c.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK; c.AHBCLKDivider = RCC_SYSCLK_DIV1;
  c.APB1CLKDivider = RCC_HCLK_DIV2; c.APB2CLKDivider = RCC_HCLK_DIV1;
  HAL_RCC_ClockConfig(&c, FLASH_LATENCY_3);
}
}  // namespace detail

namespace detail_irq {
void exti(uint8_t n) {
  if (__HAL_GPIO_EXTI_GET_IT(1u << n)) {
    __HAL_GPIO_EXTI_CLEAR_IT(1u << n);
    if (g_isr[n].cb) g_isr[n].cb(g_isr[n].ctx);
  }
}
void uart(int slot) { uart_irq(slot); }
}  // namespace detail_irq
}  // namespace verino

extern "C" {
using verino::detail_irq::exti;
void EXTI0_IRQHandler(void) { exti(0); }
void EXTI1_IRQHandler(void) { exti(1); }
void EXTI2_IRQHandler(void) { exti(2); }
void EXTI3_IRQHandler(void) { exti(3); }
void EXTI4_IRQHandler(void) { exti(4); }
void EXTI9_5_IRQHandler(void) { for (uint8_t n = 5; n <= 9; ++n) exti(n); }
void EXTI15_10_IRQHandler(void) { for (uint8_t n = 10; n <= 15; ++n) exti(n); }
void USART1_IRQHandler(void) { verino::detail_irq::uart(0); }
void USART2_IRQHandler(void) { verino::detail_irq::uart(1); }
void USART6_IRQHandler(void) { verino::detail_irq::uart(2); }
}
#endif
