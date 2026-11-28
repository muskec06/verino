// NXP i.MX RT backend (plan C-65, change note 0010), first slice: system tick, log console on LPUART1, GPIO and
// vr::Timer on the GPTs, written straight on the registers of chipdata/nxp/<soc>/include/MIMXRT1064.h.
// Simulator-first: the clock tree, the pad configuration (IOMUXC), the baud divider and the boot header are not
// done yet, so the build is meant for Simora (Renode, RAM link) until the hardware check of C-65 step 7.
// Build flags: VR_MCUX_SYSTICK_HZ (the clock SysTick counts at; Renode fixes it at 72 MHz) and VR_MCUX_GPT_HZ
// (the clock the GPT counts at). Apache-2.0.
#if defined(VR_BACKEND_MCUX)
#include "verino.h"
#include "fsl_device_registers.h"

#include <stdarg.h>

#ifndef VR_MCUX_SYSTICK_HZ
#define VR_MCUX_SYSTICK_HZ 72000000u
#endif
#ifndef VR_MCUX_GPT_HZ
#define VR_MCUX_GPT_HZ 24000000u
#endif
#ifndef VR_LOG_UART_PORT
#define VR_LOG_UART_PORT 1
#endif

namespace verino {
namespace {
volatile uint32_t g_ms = 0;
constexpr uint32_t kReload = VR_MCUX_SYSTICK_HZ / 1000u - 1u;

LPUART_Type* const kUarts[] = {nullptr, LPUART1, LPUART2, LPUART3, LPUART4, LPUART5, LPUART6, LPUART7, LPUART8};

void log_write(const char* s, size_t n) {
  LPUART_Type* u = kUarts[VR_LOG_UART_PORT];
  for (size_t i = 0; i < n; ++i) {
    while (!(u->STAT & LPUART_STAT_TDRE_MASK)) {
    }
    u->DATA = uint8_t(s[i]);
  }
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

// PinId = (GPIO instance - 1) * 32 + bit, so GPIO1_IO09 is 9 and GPIO2_IO03 is 35.
GPIO_Type* const kGpio[] = {GPIO1, GPIO2, GPIO3, GPIO4, GPIO5};
constexpr uint8_t kGpioCount = sizeof kGpio / sizeof kGpio[0];
}  // namespace

NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) __enable_irq();
}

uint32_t millis() { return g_ms; }
uint32_t micros() {
  uint32_t ms, val;
  do {   // a tick between the two reads would pair the old millisecond with a restarted counter
    ms = g_ms;
    val = SysTick->VAL;
  } while (ms != g_ms);
  return ms * 1000u + (kReload - val) * 1000u / (kReload + 1u);
}
void delay_ms(uint32_t ms) {
  const uint32_t t0 = millis();
  while (millis() - t0 < ms) {
  }
}
void delay_us(uint32_t us) {
  const uint32_t t0 = micros();
  while (micros() - t0 < us) {
  }
}

Err Pin::begin() {
  if (id_ >= kGpioCount * 32u) return Err::Invalid;
  GPIO_Type* g = kGpio[id_ >> 5];
  const uint32_t bit = 1u << (id_ & 31u);
  if (mode_ == Output) g->GDIR |= bit;
  else g->GDIR &= ~bit;
  return Err::Ok;
}
void Pin::high() { kGpio[id_ >> 5]->DR_SET = 1u << (id_ & 31u); }
void Pin::low() { kGpio[id_ >> 5]->DR_CLEAR = 1u << (id_ & 31u); }
void Pin::toggle() { kGpio[id_ >> 5]->DR_TOGGLE = 1u << (id_ & 31u); }
bool Pin::read() const {
  GPIO_Type* g = kGpio[id_ >> 5];
  const uint32_t bit = 1u << (id_ & 31u);
  return ((g->GDIR & bit) ? g->DR : g->PSR) & bit;   // an output reads its latch (Renode's PSR ignores it)
}


// Pin interrupts: edge selected in ICR1/ICR2 (2 bits a pin: 2 rising, 3 falling), delivered by the combined
// 0..15 and 16..31 interrupt of each GPIO instance; up to kMaxPinIsr pins at a time.
namespace {
constexpr uint8_t kMaxPinIsr = 8;
struct PinIsr {
  uint8_t id;
  Pin::Callback cb;
  void* ctx;
} g_pin_isr[kMaxPinIsr];
uint8_t g_pin_isr_n = 0;
constexpr IRQn_Type kGpioIrqLow[] = {GPIO1_Combined_0_15_IRQn, GPIO2_Combined_0_15_IRQn, GPIO3_Combined_0_15_IRQn,
                                     GPIO4_Combined_0_15_IRQn, GPIO5_Combined_0_15_IRQn};
constexpr IRQn_Type kGpioIrqHigh[] = {GPIO1_Combined_16_31_IRQn, GPIO2_Combined_16_31_IRQn, GPIO3_Combined_16_31_IRQn,
                                      GPIO4_Combined_16_31_IRQn, GPIO5_Combined_16_31_IRQn};
void gpio_isr(uint8_t inst, uint32_t mask) {
  GPIO_Type* g = kGpio[inst];
  uint32_t pending = g->ISR & g->IMR & mask;
  g->ISR = pending;
  for (uint8_t i = 0; i < g_pin_isr_n; ++i) {
    const PinIsr& p = g_pin_isr[i];
    if ((p.id >> 5) == inst && (pending >> (p.id & 31u) & 1u) && p.cb) p.cb(p.ctx);
  }
}
}  // namespace

void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) {
  GPIO_Type* g = kGpio[id_ >> 5];
  const uint32_t n = id_ & 31u, bit = 1u << n;
  uint8_t slot = g_pin_isr_n;
  for (uint8_t i = 0; i < g_pin_isr_n; ++i) if (g_pin_isr[i].id == id_) slot = i;
  if (!cb) {   // detach
    g->IMR &= ~bit;
    if (slot < g_pin_isr_n) g_pin_isr[slot].cb = nullptr;
    return;
  }
  if (slot == g_pin_isr_n) {
    if (g_pin_isr_n >= kMaxPinIsr) return;
    ++g_pin_isr_n;
  }
  g_pin_isr[slot] = {id_, cb, ctx};
  volatile uint32_t& icr = n < 16 ? g->ICR1 : g->ICR2;
  const uint32_t sh = (n & 15u) * 2u;
  icr = (icr & ~(3u << sh)) | ((edge ? 2u : 3u) << sh);
  g->EDGE_SEL &= ~bit;
  g->ISR = bit;
  g->IMR |= bit;
  NVIC_EnableIRQ(n < 16 ? kGpioIrqLow[id_ >> 5] : kGpioIrqHigh[id_ >> 5]);
}

// vr::Timer on GPT1 and GPT2: free-running counter, output compare 1 moves on by one period in each interrupt
// (Renode's GPT ignores restart mode).
namespace {
struct TimerSlot {
  GPT_Type* gpt;
  IRQn_Type irq;
  Timer::Callback cb;
  void* ctx;
  uint32_t period;
};
TimerSlot g_timer[] = {{GPT1, GPT1_IRQn, nullptr, nullptr, 0}, {GPT2, GPT2_IRQn, nullptr, nullptr, 0}};
uint8_t g_timers_used = 0;
void timer_isr(uint8_t i) {
  TimerSlot& t = g_timer[i];
  t.gpt->SR = GPT_SR_OF1_MASK;
  t.gpt->OCR[0] += t.period;
  if (t.cb) t.cb(t.ctx);
}
}  // namespace

Err Timer::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > VR_MCUX_GPT_HZ / 2u) return Err::Invalid;
  if (g_timers_used >= sizeof g_timer / sizeof g_timer[0]) return Err::Busy;
  unit_ = g_timers_used++;
  TimerSlot& t = g_timer[unit_];
  t.cb = cb_;
  t.ctx = ctx_;
  t.gpt->CR = 0;
  t.gpt->PR = 0;
  t.period = VR_MCUX_GPT_HZ / hz_;
  t.gpt->OCR[0] = t.period;
  t.gpt->IR = GPT_IR_OF1IE_MASK;
  NVIC_EnableIRQ(t.irq);
  t.gpt->CR = GPT_CR_CLKSRC(1) | GPT_CR_ENMOD_MASK | GPT_CR_FRR_MASK | GPT_CR_EN_MASK;
  return Err::Ok;
}
void Timer::stop() {
  if (unit_ != 0xFF) g_timer[unit_].gpt->CR &= ~GPT_CR_EN_MASK;
}
void Timer::start() {
  if (unit_ != 0xFF) g_timer[unit_].gpt->CR |= GPT_CR_EN_MASK;
}

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void warn(const char* f, ...) { va_list ap; va_start(ap, f); vlog("W", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); for (;;) {} }
}  // namespace log

namespace detail {
void system_init() {
  LPUART_Type* u = kUarts[VR_LOG_UART_PORT];
  u->CTRL = LPUART_CTRL_TE_MASK | LPUART_CTRL_RE_MASK;
  SysTick->LOAD = kReload;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}
}  // namespace detail
}  // namespace verino

// The startup file ends in __START (= vr_start, set by tools/verino_pre.py): turn the FPU on before any float
// instruction, run the C++ constructors (the AutoBegin lists), then main().
extern "C" int main();
extern "C" void __libc_init_array(void);
extern "C" void vr_start() {
  SCB->CPACR |= (0xFu << 20);
  __DSB();
  __ISB();
  __libc_init_array();
  main();
  for (;;) {}
}
extern "C" void SysTick_Handler() { ++verino::g_ms; }
extern "C" void GPIO1_Combined_0_15_IRQHandler() { verino::gpio_isr(0, 0x0000FFFFu); }
extern "C" void GPIO1_Combined_16_31_IRQHandler() { verino::gpio_isr(0, 0xFFFF0000u); }
extern "C" void GPIO2_Combined_0_15_IRQHandler() { verino::gpio_isr(1, 0x0000FFFFu); }
extern "C" void GPIO2_Combined_16_31_IRQHandler() { verino::gpio_isr(1, 0xFFFF0000u); }
extern "C" void GPIO3_Combined_0_15_IRQHandler() { verino::gpio_isr(2, 0x0000FFFFu); }
extern "C" void GPIO3_Combined_16_31_IRQHandler() { verino::gpio_isr(2, 0xFFFF0000u); }
extern "C" void GPIO4_Combined_0_15_IRQHandler() { verino::gpio_isr(3, 0x0000FFFFu); }
extern "C" void GPIO4_Combined_16_31_IRQHandler() { verino::gpio_isr(3, 0xFFFF0000u); }
extern "C" void GPIO5_Combined_0_15_IRQHandler() { verino::gpio_isr(4, 0x0000FFFFu); }
extern "C" void GPIO5_Combined_16_31_IRQHandler() { verino::gpio_isr(4, 0xFFFF0000u); }
extern "C" void GPT1_IRQHandler() { verino::timer_isr(0); }
extern "C" void GPT2_IRQHandler() { verino::timer_isr(1); }
#endif
