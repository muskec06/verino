// NXP i.MX RT backend (plan C-65, change note 0010), first slice: system tick, log console on LPUART1, GPIO and
// vr::Timer on the GPTs, written straight on the registers of chipdata/nxp/<soc>/include/MIMXRT1064.h.
// Every begin() routes its pads (IOMUXC: multiplexer, input select, pulls; tables in mcuxpresso_pads.h) and refuses a
// pad that does not carry the signal. Simulator-first: the clock tree, the baud divider and the boot header are not done
// yet, so the build is meant for Simora (Renode, RAM link) until the hardware check of C-65 step 7.
// Build flags: VR_MCUX_SYSTICK_HZ (the clock SysTick counts at; Renode fixes it at 72 MHz) and VR_MCUX_GPT_HZ
// and VR_MCUX_PIT_HZ (PERCLK, which the GPTs and the PIT count; 24 MHz, set by this file unless one of the two says another). Apache-2.0.
#if defined(VR_BACKEND_MCUX)
#include "verino.h"
#include "clock64.h"
#include "wall_clock.h"
#include "verino_can.h"
#include "fsl_device_registers.h"
#include "i2c_free.h"
#include "mcuxpresso_pads.h"
#include "rtos_lock.h"   // bus and log mutexes when the project uses verino_rtos.h

#include <stdarg.h>
#include <sys/time.h>

#ifndef VR_MCUX_SYSTICK_HZ
#define VR_MCUX_SYSTICK_HZ 72000000u
#endif
#ifndef VR_MCUX_GPT_HZ
#define VR_MCUX_GPT_HZ 24000000u
#endif
#ifndef VR_MCUX_PIT_HZ
#define VR_MCUX_PIT_HZ 24000000u
#endif
#ifndef VR_LOG_UART_PORT
#define VR_LOG_UART_PORT 1
#endif
#ifndef VR_LOG_TX_PIN
#define VR_LOG_TX_PIN 12   // GPIO1_IO12 = LPUART1_TX, the EVK's debug probe
#endif

namespace verino {
namespace {
volatile uint32_t g_ms = 0;
constexpr uint32_t kReload = VR_MCUX_SYSTICK_HZ / 1000u - 1u;

LPUART_Type* const kUarts[] = {nullptr, LPUART1, LPUART2, LPUART3, LPUART4, LPUART5, LPUART6, LPUART7, LPUART8};

detail::BusLock g_i2c_lock[5], g_spi_lock[5], g_adc_lock, g_log_lock;   // empty without FreeRTOS

void log_write(const char* s, size_t n) {
  detail::BusGuard guard(g_log_lock, 100);
  if (!guard.ok()) return;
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

// SysTick time base, as on STM32 (stm32_common.cpp). With interrupts held off (vr::NoIrq: a DHT frame takes ~5 ms) g_ms stops while SysTick
// keeps wrapping. A down-counter that jumped up by more than half its period since the last look with the same g_ms has wrapped: micros() adds
// those wraps, and the outermost NoIrq hands them to g_ms when it ends (the pending SysTick interrupt counts one). Holds as long as micros() is
// called at least every 0.5 ms inside such a section.
namespace {
struct {
  uint32_t ms = 0, val = kReload, wraps = 0;   // val: the full period, or the first look takes the start for a wrap and micros() falls back at 1 ms
} g_st;

void systick_look() {   // interrupts off
  const uint32_t ms = g_ms, val = SysTick->VAL;
  if (ms != g_st.ms) {
    g_st.wraps = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) && val > kReload / 2 ? 1u : 0u;   // reloaded, not yet counted
  } else if (val > g_st.val + kReload / 2) {
    ++g_st.wraps;
  }
  g_st.ms = ms;
  g_st.val = val;
}

void systick_catch_up() {   // interrupts off
  systick_look();
  const uint32_t pending = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) ? 1u : 0u;
  if (g_st.wraps > pending) {
    const uint32_t k = g_st.wraps - pending;
    g_ms = g_ms + k;
    g_st.ms += k;
    g_st.wraps = pending;
  }
}
}  // namespace

NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) {   // nested: only the outermost lock turns interrupts back on
    systick_catch_up();
    __enable_irq();
  }
}

uint32_t millis() { return g_ms; }
uint32_t micros() {
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  systick_look();
  const uint32_t us = (g_st.ms + g_st.wraps) * 1000u + (kReload - g_st.val) * 1000u / (kReload + 1u);
  __set_PRIMASK(primask);
  return us;
}
namespace {
detail::Clock64 g_clock64;
}  // namespace
uint64_t millis64() {
  NoIrq lock;
  return g_clock64.ms(millis());
}
uint64_t micros64() {
  NoIrq lock;
  const uint32_t ms = millis();
  return g_clock64.us(ms, micros());
}
// At least `ms` (change note 0008), asleep between SysTick ticks as on STM32: the first tick may come at once, so
// one more is waited; WFI saves power and lets an emulator skip the idle time. Before (2026-12-03): millis() - t0 <
// ms returned up to one tick early (an AHT20 read 79.985 ms after its trigger, the model still busy) and spun.
void delay_ms(uint32_t ms) {
#if VR_RTOS
  if (detail::rtos_running()) {   // the other tasks run meanwhile
    const uint32_t t0 = millis(), want = ms < 0xFFFFFFFFu ? ms + 1u : ms;
    for (uint32_t done; (done = millis() - t0) < want;) vTaskDelay(TickType_t(want - done));
    return;
  }
#endif
  const uint32_t t0 = millis();
  const uint32_t want = ms < 0xFFFFFFFFu ? ms + 1u : ms;   // the longest wait stays as it is
  while (millis() - t0 < want) __WFI();                      // SysTick (or any interrupt) wakes it
}
void delay_us(uint32_t us) {
  const uint32_t t0 = micros();
  while (micros() - t0 < us) {
  }
}

// ---- pads: SW_PAD_CTL_PAD fields as in MIMXRT1064.h (RT1064 manual, IOMUXC chapter) ----
namespace {
constexpr uint32_t kDrive = IOMUXC_SW_PAD_CTL_PAD_SPEED(2) | IOMUXC_SW_PAD_CTL_PAD_DSE(6);   // 100 MHz, R0/6: the reset values
constexpr uint32_t kPull = IOMUXC_SW_PAD_CTL_PAD_PKE_MASK | IOMUXC_SW_PAD_CTL_PAD_PUE_MASK;
constexpr uint32_t kPadPlain = kDrive | IOMUXC_SW_PAD_CTL_PAD_PKE_MASK;                       // with the keeper, as after a reset
constexpr uint32_t kPadAnalog = 0;                                                            // no keeper, no pull, no drive
constexpr uint32_t kPadFloat = kDrive | IOMUXC_SW_PAD_CTL_PAD_HYS_MASK;
constexpr uint32_t kPadUp = kPadFloat | kPull | IOMUXC_SW_PAD_CTL_PAD_PUS(2);                 // 100 k up
constexpr uint32_t kPadDown = kPadFloat | kPull | IOMUXC_SW_PAD_CTL_PAD_PUS(0);               // 100 k down
constexpr uint32_t kPadI2c = kPadFloat | kPull | IOMUXC_SW_PAD_CTL_PAD_PUS(3) | IOMUXC_SW_PAD_CTL_PAD_ODE_MASK;   // 22 k up
constexpr uint32_t kSion = 1u << 4;   // the input path stays on whatever the mode: an open-drain bus reads its own lines

bool pad_write(PinId pin, uint32_t mux, uint32_t ctl) {
  if (pin == 4 * 32) {   // GPIO5_IO00 = WAKEUP, in the always-on domain
    IOMUXC_SNVS->SW_MUX_CTL_PAD_WAKEUP = mux;
    IOMUXC_SNVS->SW_PAD_CTL_PAD_WAKEUP = ctl;
    return true;
  }
  if (pin >= sizeof kPadMux || kPadMux[pin] == 0xFF) return false;
  IOMUXC->SW_MUX_CTL_PAD[kPadMux[pin]] = mux;
  IOMUXC->SW_PAD_CTL_PAD[kPadMux[pin]] = ctl;
  return true;
}

Err pad_gpio(PinId pin, uint32_t ctl) {   // ALT5 is GPIO on every pad
  if (pad_write(pin, 5, ctl)) return Err::Ok;
  log::error("GPIO%u_IO%02u: no such pad", unsigned(pin / 32u + 1u), unsigned(pin & 31u));
  return Err::Invalid;
}

// Route `signal` (unit << 4 | role, as in mcuxpresso_pads.h) to the pad; kNoPin: that line is not used.
template <size_t N>
Err pad_route(const PadRoute (&table)[N], const char* unit, const char* role, uint8_t signal, PinId pin, uint32_t ctl,
              uint32_t sion = 0) {
  if (pin == kNoPin) return Err::Ok;
  for (const PadRoute& r : table)
    if (r.pin == pin && r.signal == signal) {
      if (r.select != 0xFF) (&IOMUXC->SELECT_INPUT[0])[r.select] = r.value;
      pad_write(pin, r.mode | sion, ctl);
      return Err::Ok;
    }
  log::error("GPIO%u_IO%02u does not carry %s%u %s", unsigned(pin / 32u + 1u), unsigned(pin & 31u), unit, unsigned(signal >> 4),
             role);
  return Err::Invalid;
}
}  // namespace

Err Pin::begin() {
  if (id_ >= kGpioCount * 32u) return Err::Invalid;
  const Err e = pad_gpio(id_, mode_ == Output ? kPadPlain : mode_ == Input ? kPadFloat : mode_ == InputPulldown ? kPadDown : kPadUp);
  if (e != Err::Ok) return e;
  GPIO_Type* g = kGpio[id_ >> 5];
  const uint32_t bit = 1u << (id_ & 31u);
  if (mode_ == OpenDrain) g->DR_CLEAR = bit;   // open drain by direction: output low or input (released)
  if (mode_ == Output) g->GDIR |= bit;
  else g->GDIR &= ~bit;
  return Err::Ok;
}
void Pin::high() {
  if (mode_ == OpenDrain) kGpio[id_ >> 5]->GDIR &= ~(1u << (id_ & 31u));   // release: the pull-up takes it
  else kGpio[id_ >> 5]->DR_SET = 1u << (id_ & 31u);
}
void Pin::low() {
  if (mode_ == OpenDrain) kGpio[id_ >> 5]->GDIR |= 1u << (id_ & 31u);       // DR is 0: drive low
  else kGpio[id_ >> 5]->DR_CLEAR = 1u << (id_ & 31u);
}
void Pin::toggle() {
  if (mode_ == OpenDrain) (kGpio[id_ >> 5]->GDIR & (1u << (id_ & 31u))) ? high() : low();
  else kGpio[id_ >> 5]->DR_TOGGLE = 1u << (id_ & 31u);
}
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

namespace {
void attach_gpio(uint8_t id_, Pin::Callback cb, void* ctx, uint8_t edge) {   // edge: 0 falling, 1 rising, 2 both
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
  icr = (icr & ~(3u << sh)) | ((edge == 1 ? 2u : 3u) << sh);
  if (edge == 2) g->EDGE_SEL |= bit; else g->EDGE_SEL &= ~bit;   // 2: both edges
  g->ISR = bit;
  g->IMR |= bit;
  NVIC_SetPriority(n < 16 ? kGpioIrqLow[id_ >> 5] : kGpioIrqHigh[id_ >> 5], 5);   // as on STM32; 0, the reset value, is above FreeRTOS
  NVIC_EnableIRQ(n < 16 ? kGpioIrqLow[id_ >> 5] : kGpioIrqHigh[id_ >> 5]);
}
}  // namespace

void Pin::on_falling(Callback cb, void* ctx) { attach_gpio(id_, cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach_gpio(id_, cb, ctx, 1); }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) { attach_gpio(id_, cb, ctx, edge); }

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

// PERCLK from the crystal, undivided (RT1064 header, CCM_CSCMR1): what the boot ROM leaves is not relied on. A build that names another
// rate has set the clock itself.
static void perclk_24m() {
#if VR_MCUX_GPT_HZ == 24000000u && VR_MCUX_PIT_HZ == 24000000u
  const uint32_t want = (CCM->CSCMR1 & ~(CCM_CSCMR1_PERCLK_PODF_MASK | CCM_CSCMR1_PERCLK_CLK_SEL_MASK)) | CCM_CSCMR1_PERCLK_CLK_SEL(1);
  if (CCM->CSCMR1 != want) CCM->CSCMR1 = want;
#endif
}

Err Timer::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > VR_MCUX_GPT_HZ / 2u) return Err::Invalid;
  if (g_timers_used >= sizeof g_timer / sizeof g_timer[0]) return Err::Busy;
  unit_ = g_timers_used++;
  TimerSlot& t = g_timer[unit_];
  t.cb = cb_;
  t.ctx = ctx_;
  perclk_24m();
  t.gpt->CR = 0;
  t.gpt->PR = 0;
  t.period = VR_MCUX_GPT_HZ / hz_;
  t.gpt->OCR[0] = t.period;
  t.gpt->IR = GPT_IR_OF1IE_MASK;
  NVIC_SetPriority(t.irq, 5);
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

// ---- Uart: LPUART1..8, receive into a ring filled by the RX interrupt ----
// The baud divider assumes the LPUART root clock VR_MCUX_UART_CLK_HZ (no clock tree yet: checked on hardware in C-65 step 7).
#ifndef VR_MCUX_UART_CLK_HZ
#define VR_MCUX_UART_CLK_HZ 80000000u
#endif
#ifndef VR_UART_RX_BUFFER
#define VR_UART_RX_BUFFER 256
#endif
static_assert(VR_UART_RX_BUFFER >= 16 && VR_UART_RX_BUFFER <= 4096, "VR_UART_RX_BUFFER: 16 .. 4096 bytes");
namespace {
struct Ring {
  volatile uint8_t buf[VR_UART_RX_BUFFER];
  volatile uint16_t head, tail;
};
Ring g_rings[9];
bool g_uart_open[9];
uint32_t lpuart_baud(uint32_t was, uint32_t sbr) {
  return (was & ~(LPUART_BAUD_SBR_MASK | LPUART_BAUD_OSR_MASK)) | LPUART_BAUD_SBR(sbr) | LPUART_BAUD_OSR(15);
}
}  // namespace

void uart_isr(uint8_t n) {
  LPUART_Type* u = kUarts[n];
  Ring& r = g_rings[n];
  if (u->STAT & LPUART_STAT_OR_MASK) u->STAT = LPUART_STAT_OR_MASK;   // overrun: write 1 to clear
  while (u->STAT & LPUART_STAT_RDRF_MASK) {
    uint8_t b = uint8_t(u->DATA);
    uint16_t next = uint16_t((r.head + 1) % VR_UART_RX_BUFFER);
    if (next != r.tail) { r.buf[r.head] = b; r.head = next; }   // a full ring drops the byte
  }
}

Err Uart::begin() {
  if (bus_.port < 1 || bus_.port > 8 || baud_ == 0) return Err::Invalid;
  if (g_uart_open[bus_.port]) return Err::Ok;
  LPUART_Type* u = kUarts[bus_.port];
  // baud = clock / (OSR + 1) / SBR, OSR 15 (16x oversampling)
  uint32_t sbr = (VR_MCUX_UART_CLK_HZ + 8u * baud_) / (16u * baud_);
  if (sbr < 1 || sbr > 0x1FFF) return Err::Invalid;
  const uint8_t sig = uint8_t(bus_.port << 4);
  if (Err e = pad_route(kUartPads, "LPUART", "TX", sig, bus_.tx, kPadPlain); e != Err::Ok) return e;
  if (Err e = pad_route(kUartPads, "LPUART", "RX", sig | 1u, bus_.rx, kPadUp); e != Err::Ok) return e;
  u->CTRL = 0;
  u->BAUD = lpuart_baud(u->BAUD, sbr);
  u->CTRL = LPUART_CTRL_TE_MASK | (bus_.rx != kNoPin ? (LPUART_CTRL_RE_MASK | LPUART_CTRL_RIE_MASK) : 0u);
  if (bus_.rx != kNoPin) {
    IRQn_Type irq = IRQn_Type(LPUART1_IRQn + bus_.port - 1);
    NVIC_SetPriority(irq, 6);
    NVIC_EnableIRQ(irq);
  }
  g_uart_open[bus_.port] = true;
  return Err::Ok;
}
size_t Uart::write(const uint8_t* d, size_t n) {
  if (bus_.port < 1 || bus_.port > 8 || !g_uart_open[bus_.port]) return 0;
  LPUART_Type* u = kUarts[bus_.port];
  uint32_t t0 = millis(), limit = uint32_t(n * 10000u / baud_) + 10;
  for (size_t i = 0; i < n; ++i) {
    while (!(u->STAT & LPUART_STAT_TDRE_MASK)) if (millis() - t0 > limit) return i;
    u->DATA = d[i];
  }
  return n;
}
Err Uart::flush(uint32_t timeout_ms) {
  if (bus_.port < 1 || bus_.port > 8) return Err::Invalid;
  LPUART_Type* u = kUarts[bus_.port];
  for (uint32_t t = millis(); !(u->STAT & LPUART_STAT_TC_MASK);)
    if (millis() - t > timeout_ms) return Err::Timeout;
  return Err::Ok;
}
size_t Uart::available() {
  if (bus_.port < 1 || bus_.port > 8) return 0;
  Ring& r = g_rings[bus_.port];
  return (r.head + VR_UART_RX_BUFFER - r.tail) % VR_UART_RX_BUFFER;
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  if (bus_.port < 1 || bus_.port > 8) return 0;
  Ring& r = g_rings[bus_.port];
  uint32_t start = millis();
  size_t k = 0;
  while (k < n) {
    if (r.tail != r.head) {
      buf[k++] = r.buf[r.tail];
      r.tail = uint16_t((r.tail + 1) % VR_UART_RX_BUFFER);
    } else if (millis() - start >= timeout_ms) {
      break;
    }
  }
  return k;
}

// AnalogIn on ADC1 and ADC2, 12 bit, software-triggered. The pad to channel table is not in the SDK header;
// it comes from the Teensy 4 core (PaulStoffregen/cores, teensy4/analog.c, RT1062: same pads and ADC IP as
// the RT1064) and agrees with NXP's RT1064 pin data (chipdata/nxp/mimxrt1064/pads.yaml, tests/test_pins_imxrt.py).
// UNVERIFIED on a real RT1064 board (task C-65 step 7). Zephyr's board doc lists AD_B1_10 as channel 1; NXP's data says 15.
// Pad GPIO_AD_B0_n is GPIO1_IOn, GPIO_AD_B1_n is GPIO1_IO(16+n).
namespace {
struct AdcPad { uint8_t io; uint8_t unit; uint8_t ch; };
constexpr AdcPad kAdcPads[] = {
    {12, 1, 1},  {13, 1, 2},                       // AD_B0_12, AD_B0_13
    {16 + 0, 1, 5},  {16 + 1, 1, 6},  {16 + 2, 1, 7},  {16 + 3, 1, 8},  {16 + 4, 1, 9},   {16 + 5, 1, 10},
    {16 + 6, 1, 11}, {16 + 7, 1, 12}, {16 + 8, 1, 13}, {16 + 9, 1, 14}, {16 + 10, 1, 15}, {16 + 11, 1, 0},
    {16 + 12, 2, 1}, {16 + 13, 2, 2}, {16 + 14, 2, 3}, {16 + 15, 2, 4},                  // ADC2 as in the Teensy core
};
ADC_Type* adc_base(uint8_t unit) { return unit == 1 ? ADC1 : ADC2; }
bool adc_ready[3];

bool adc_wait(volatile uint32_t* reg, uint32_t mask, bool set) {
  for (uint32_t i = 0; i < 200000u; ++i)
    if (((*reg & mask) != 0) == set) return true;
  return false;
}
}  // namespace

namespace {
// The pad's ADC unit and channel; powers and calibrates the unit on first use. AnalogIn and AnalogStream.
Err adc_open(PinId pin, uint8_t* unit, uint8_t* channel) {
  const AdcPad* pad = nullptr;
  if (pin < 32)   // GPIO1 only: the pads with an ADC input are all on GPIO1
    for (const AdcPad& a : kAdcPads)
      if (a.io == pin) pad = &a;
  if (!pad) {
    log::error("GPIO1_IO%02u has no ADC input", unsigned(pin & 31u));
    return Err::Invalid;
  }
  if (Err e = pad_gpio(pin, kPadAnalog); e != Err::Ok) return e;   // the keeper would pull at the source
  ADC_Type* a = adc_base(pad->unit);
  if (!adc_ready[pad->unit]) {
    if (pad->unit == 1) CCM->CCGR1 |= CCM_CCGR1_CG8_MASK; else CCM->CCGR1 |= CCM_CCGR1_CG4_MASK;
    a->CFG = ADC_CFG_MODE(2) | ADC_CFG_ADICLK(3) | ADC_CFG_ADIV(1) | ADC_CFG_ADHSC_MASK;   // 12 bit, async clock
    a->GC = ADC_GC_CAL_MASK;
    if (!adc_wait(&a->GC, ADC_GC_CAL_MASK, false)) return Err::Timeout;
    adc_ready[pad->unit] = true;
  }
  *unit = pad->unit;
  *channel = pad->ch;
  return Err::Ok;
}
}  // namespace

Err AnalogIn::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  return adc_open(pin_, &unit_, &channel_);
}

std::optional<uint16_t> AnalogIn::read_raw() {
  if (channel_ == 0xFF) return std::nullopt;
  detail::BusGuard guard(g_adc_lock, 50);
  if (!guard.ok()) return std::nullopt;
  ADC_Type* a = adc_base(unit_);
  a->HC[0] = ADC_HC_ADCH(channel_);
  if (!adc_wait(&a->HS, ADC_HS_COCO0_MASK, true)) return std::nullopt;
  return uint16_t(a->R[0] & 0xFFFu);
}

// Raw against a 3.3 V reference: the board's VREFH is not measured and there is no factory calibration.
std::optional<uint16_t> AnalogIn::read_mv() {
  auto raw = read_raw();
  if (!raw) return std::nullopt;
  return uint16_t((uint32_t(*raw) * 3300u + 2047u) / 4095u);
}

// AnalogStream: PIT channel 0 interrupts at the stream rate; its handler takes the conversion it started on the
// previous tick (COCO0 set) and starts the next one, so it never waits for the ADC. One stream at a time; the
// stream owns its ADC unit's HC0, so an AnalogIn on the same unit reads while streaming are not allowed.
// Not ADC_ETC/XBAR/eDMA (hardware-triggered, no interrupt per sample): Renode has none of them, and at 20 kHz
// the interrupt costs a few percent of a 600 MHz Cortex-M7. The PIT counts PERCLK_CLK_ROOT,
// VR_MCUX_PIT_HZ (24 MHz, perclk_24m()); its clock gate CCGR1 CG6
// is from the SDK's fsl_clock.h (kCLOCK_Pit). NOT checked on a real board.
#ifndef VR_ANALOG_STREAM_SAMPLES
#define VR_ANALOG_STREAM_SAMPLES 256
#endif
namespace {
struct StreamState {
  ADC_Type* adc = nullptr;
  uint8_t channel = 0;
  volatile uint16_t head = 0;
  uint16_t ring[VR_ANALOG_STREAM_SAMPLES] = {};   // {}: constant init, dropped when unused
};
StreamState g_stream;
}  // namespace

void stream_isr() {
  StreamState& s = g_stream;
  PIT->CHANNEL[0].TFLG = PIT_TFLG_TIF_MASK;
  if (!s.adc) return;
  if (s.adc->HS & ADC_HS_COCO0_MASK) {   // reading R0 clears COCO0
    s.ring[s.head] = uint16_t(s.adc->R[0] & 0xFFFu);
    s.head = uint16_t((s.head + 1) % VR_ANALOG_STREAM_SAMPLES);
  }
  s.adc->HC[0] = ADC_HC_ADCH(s.channel);   // the next sample, taken on the next tick
}

Err AnalogStream::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > VR_MCUX_PIT_HZ / 100u) {   // at least 100 PIT counts per sample
    log::error("AnalogStream: %u Hz is outside 1 .. %u Hz here", unsigned(hz_), unsigned(VR_MCUX_PIT_HZ / 100u));
    return Err::Invalid;
  }
  if (g_stream.adc) {
    log::error("AnalogStream: one stream at a time on this chip");
    return Err::Busy;
  }
  uint8_t unit = 0, ch = 0;
  Err e = adc_open(pin_, &unit, &ch);
  if (e != Err::Ok) return e;
  g_stream.channel = ch;
  g_stream.head = 0;
  g_stream.adc = adc_base(unit);
  perclk_24m();
  CCM->CCGR1 |= CCM_CCGR1_CG6_MASK;   // PIT clock gate (kCLOCK_Pit)
  PIT->MCR = 0;                        // module on (MDIS = 0), timers run in debug halt too (FRZ = 0)
  PIT->CHANNEL[0].TCTRL = 0;
  PIT->CHANNEL[0].LDVAL = VR_MCUX_PIT_HZ / hz_ - 1u;
  PIT->CHANNEL[0].TFLG = PIT_TFLG_TIF_MASK;
  NVIC_SetPriority(PIT_IRQn, 2);
  NVIC_EnableIRQ(PIT_IRQn);
  g_stream.adc->HC[0] = ADC_HC_ADCH(ch);   // the first conversion
  PIT->CHANNEL[0].TCTRL = PIT_TCTRL_TIE_MASK | PIT_TCTRL_TEN_MASK;
  tail_ = 0;
  channel_ = ch;
  return Err::Ok;
}

size_t AnalogStream::available() {
  if (channel_ == 0xFF) return 0;
  return (g_stream.head + VR_ANALOG_STREAM_SAMPLES - tail_) % VR_ANALOG_STREAM_SAMPLES;
}

size_t AnalogStream::read(uint16_t* raw, size_t n) {
  size_t k = 0;
  if (channel_ == 0xFF) return 0;
  for (uint16_t at = g_stream.head; k < n && tail_ != at; ++k) {
    raw[k] = g_stream.ring[tail_];
    tail_ = uint16_t((tail_ + 1) % VR_ANALOG_STREAM_SAMPLES);
  }
  return k;
}

// As AnalogIn::read_mv(): against 3.3 V, VREFH not measured.
uint16_t AnalogStream::to_mv(uint16_t raw) const { return uint16_t((uint32_t(raw) * 3300u + 2047u) / 4095u); }

// Spi on LPSPI1..4, master, polled, one byte per frame. Chip select is a GPIO (the Spi API drives it). The
// LPSPI root clock is assumed to be VR_MCUX_SPI_CLK_HZ (default 60 MHz) because the clock tree is not set up
// yet (C-65). Not checked on a real board.
#ifndef VR_MCUX_SPI_CLK_HZ
#define VR_MCUX_SPI_CLK_HZ 60000000u
#endif
namespace {
LPSPI_Type* const kSpis[] = {nullptr, LPSPI1, LPSPI2, LPSPI3, LPSPI4};

bool spi_wait(volatile uint32_t* sr, uint32_t mask) {
  for (uint32_t i = 0; i < 200000u; ++i)
    if (*sr & mask) return true;
  return false;
}
}  // namespace

Err Spi::begin() {
  if (bus_.port < 1 || bus_.port > 4) return Err::Invalid;
  const uint8_t sig = uint8_t(bus_.port << 4);
  if (Err e = pad_route(kSpiPads, "LPSPI", "SCK", sig, bus_.sck, kPadPlain); e != Err::Ok) return e;
  if (Err e = pad_route(kSpiPads, "LPSPI", "SDO", sig | 1u, bus_.mosi, kPadPlain); e != Err::Ok) return e;
  if (Err e = pad_route(kSpiPads, "LPSPI", "SDI", sig | 2u, bus_.miso, kPadUp); e != Err::Ok) return e;
  g_spi_lock[bus_.port].create();
  CCM->CCGR1 |= 3u << (2u * (bus_.port - 1u));   // CG0..CG3 = LPSPI1..4
  LPSPI_Type* s = kSpis[bus_.port];
  s->CR = LPSPI_CR_RST_MASK;
  s->CR = 0;
  s->CFGR1 = LPSPI_CFGR1_MASTER_MASK;
  s->CR = LPSPI_CR_MEN_MASK;
  return Err::Ok;
}

Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r, size_t rn,
                  bool duplex) {
  if (bus_.port < 1 || bus_.port > 4 || hz == 0) return Err::Invalid;
  detail::BusGuard guard(g_spi_lock[bus_.port], 50);   // one CS cycle per task at a time
  if (!guard.ok()) return Err::Busy;
  LPSPI_Type* s = kSpis[bus_.port];
  uint32_t div = VR_MCUX_SPI_CLK_HZ / hz;
  div = div > 2u ? div - 2u : 0u;
  if (div > 255u) div = 255u;
  s->CR &= ~LPSPI_CR_MEN_MASK;
  s->CCR = LPSPI_CCR_SCKDIV(div);
  s->CR |= LPSPI_CR_MEN_MASK;
  s->TCR = LPSPI_TCR_FRAMESZ(7) | LPSPI_TCR_CPOL((mode >> 1) & 1u) | LPSPI_TCR_CPHA(mode & 1u);
  s->SR = 0x3F00u;   // clear the status flags
  GPIO_Type* g = cs == kNoPin ? nullptr : kGpio[cs >> 5];
  const uint32_t bit = cs == kNoPin ? 0u : 1u << (cs & 31u);
  if (g) {
    if (!(g->GDIR & bit)) {   // idle high before the first select
      if (Err e = pad_gpio(cs, kPadPlain); e != Err::Ok) return e;
      NoIrq lock;   // DR and GDIR are shared with every other pin of the port
      g->DR |= bit;
      g->GDIR |= bit;
    }
    NoIrq lock;
    g->DR &= ~bit;   // plain DR writes: Renode's IMXRT_GPIO does not report DR_SET/DR_CLEAR to connected lines here
  }
  Err e = Err::Ok;
  const size_t total = duplex ? wn : wn + rn;
  for (size_t i = 0; i < total && e == Err::Ok; ++i) {
    uint8_t out = i < wn ? (w ? w[i] : 0u) : 0u;
    if (!spi_wait(&s->SR, LPSPI_SR_TDF_MASK)) { e = Err::Timeout; break; }
    s->TDR = out;
    if (!spi_wait(&s->SR, LPSPI_SR_RDF_MASK)) { e = Err::Timeout; break; }
    uint8_t in = uint8_t(s->RDR);
    if (r && duplex) r[i] = in;
    else if (r && i >= wn) r[i - wn] = in;
  }
  if (g) {
    NoIrq lock;
    g->DR |= bit;
  }
  return e;
}

// I2c on LPI2C1..4, master, polled, through the command FIFO (MTDR). The LPI2C root
// clock is assumed to be VR_MCUX_I2C_CLK_HZ (default 60 MHz, the SDK board setting) because the clock tree is
// not set up yet (C-65); the SCL timing below follows the reference manual's period formula but is NOT checked
// on a real board. Renode has no LPI2C model: Simora supplies one (ImxrtLpi2c.cs).
#ifndef VR_MCUX_I2C_CLK_HZ
#define VR_MCUX_I2C_CLK_HZ 60000000u
#endif
namespace {
LPI2C_Type* const kI2cs[] = {nullptr, LPI2C1, LPI2C2, LPI2C3, LPI2C4};
constexpr uint32_t kCmdTx = LPI2C_MTDR_CMD(0u), kCmdRx = LPI2C_MTDR_CMD(1u), kCmdStop = LPI2C_MTDR_CMD(2u), kCmdStart = LPI2C_MTDR_CMD(4u);   // 3 receives and discards
constexpr uint32_t kMsrErr = 0x7F00u & ~LPI2C_MSR_SDF_MASK & ~(1u << 8);   // NDF, ALF, FEF, PLTF, DMF

bool i2c_wait(LPI2C_Type* i, uint32_t mask) {
  for (uint32_t n = 0; n < 400000u; ++n)
    if (i->MSR & (mask | kMsrErr)) return true;
  return false;
}

// Pushes a command word once the FIFO has room; stops on a bus error flag.
Err i2c_cmd(LPI2C_Type* i, uint32_t word) {
  if (!i2c_wait(i, LPI2C_MSR_TDF_MASK)) return Err::Timeout;
  if (i->MSR & kMsrErr) return (i->MSR & LPI2C_MSR_NDF_MASK) ? Err::Nack : Err::Busy;
  i->MTDR = word;
  return Err::Ok;
}

// started: whether the START left the unit (with an error; MBF is set from START to STOP).
Err i2c_finish(LPI2C_Type* i, Err e, bool& started) {
  started = i->MSR & LPI2C_MSR_MBF_MASK;
  if (!started && e == Err::Timeout) return e;   // no START, no STOP
  if (e == Err::Ok) {
    e = i2c_cmd(i, kCmdStop);
    if (e == Err::Ok) {
      for (uint32_t n = 0; n < 400000u && !(i->MSR & (LPI2C_MSR_SDF_MASK | kMsrErr)); ++n) {}
      if (i->MSR & kMsrErr) e = (i->MSR & LPI2C_MSR_NDF_MASK) ? Err::Nack : Err::Busy;
    }
  } else {
    i->MTDR = kCmdStop;   // a NACK or error: the FIFO is flushed on the chip, STOP releases the bus
    for (uint32_t n = 0; n < 400000u && !(i->MSR & LPI2C_MSR_SDF_MASK); ++n) {}
  }
  i->MSR = 0x7F00u;   // clear the flags
  return e;
}

Err i2c_start(LPI2C_Type* i, uint8_t addr, bool read) { return i2c_cmd(i, kCmdStart | (uint32_t(addr) << 1) | (read ? 1u : 0u)); }

Err i2c_rx(LPI2C_Type* i, uint8_t* r, size_t rn) {
  while (rn) {
    size_t chunk = rn > 256 ? 256 : rn;
    Err e = i2c_cmd(i, kCmdRx | uint32_t(chunk - 1));
    if (e != Err::Ok) return e;
    for (size_t k = 0; k < chunk; ++k) {
      uint32_t v = 0;
      uint32_t n = 0;
      do {
        v = i->MRDR;
        if (!(v & (1u << 14))) break;
        if (i->MSR & kMsrErr) return Err::Busy;
      } while (++n < 400000u);
      if (v & (1u << 14)) return Err::Timeout;
      *r++ = uint8_t(v);
    }
    rn -= chunk;
  }
  return Err::Ok;
}
}  // namespace

namespace {
Err i2c_pads(const I2cBus& bus_) {
  const uint8_t sig = uint8_t(bus_.port << 4);
  if (Err e = pad_route(kI2cPads, "LPI2C", "SCL", sig, bus_.scl, kPadI2c, kSion); e != Err::Ok) return e;
  if (Err e = pad_route(kI2cPads, "LPI2C", "SDA", sig | 1u, bus_.sda, kPadI2c, kSion); e != Err::Ok) return e;
  return Err::Ok;
}

void i2c_unit(LPI2C_Type* i, uint32_t hz_) {
  i->MCR = LPI2C_MCR_RST_MASK;
  i->MCR = 0;
  uint32_t cycles = VR_MCUX_I2C_CLK_HZ / (hz_ ? hz_ : 100000u);
  if (cycles < 12u) cycles = 12u;
  uint32_t lo = (cycles - 2u) * 2u / 3u;
  uint32_t hi = (cycles - 2u) - lo;
  uint32_t presc = 0;
  while ((lo > 63u || hi > 63u) && presc < 7u) { ++presc; lo = (cycles >> presc); lo = (lo - 2u) * 2u / 3u; hi = ((cycles >> presc) - 2u) - lo; }
  if (lo > 63u) lo = 63u;
  if (hi > 63u) hi = 63u;
  i->MCFGR1 = presc;
  i->MCCR0 = LPI2C_MCCR0_CLKLO(lo) | LPI2C_MCCR0_CLKHI(hi) | LPI2C_MCCR0_SETHOLD(hi > 2u ? hi : 2u) | LPI2C_MCCR0_DATAVD(lo / 2u);
  i->MCR = LPI2C_MCR_MEN_MASK;
}

struct I2cLines {   // SDA and SCL as open-drain GPIOs: low is an output of 0, high an input
  GPIO_Type *da, *cl;
  uint32_t da_bit, cl_bit;
  explicit I2cLines(const I2cBus& b)
      : da(kGpio[b.sda >> 5]), cl(kGpio[b.scl >> 5]), da_bit(1u << (b.sda & 31u)), cl_bit(1u << (b.scl & 31u)) {
    sda(true);
    scl(true);
    da->DR_CLEAR = da_bit;
    cl->DR_CLEAR = cl_bit;
    pad_gpio(b.sda, kPadI2c);
    pad_gpio(b.scl, kPadI2c);
  }
  static void set(GPIO_Type* g, uint32_t bit, bool high) {
    NoIrq lock;   // GDIR is shared with the port's other pins
    g->GDIR = high ? g->GDIR & ~bit : g->GDIR | bit;
  }
  void scl(bool high) { set(cl, cl_bit, high); }
  void sda(bool high) { set(da, da_bit, high); }
  bool sda_high() const { return da->PSR & da_bit; }
};

// Runs a transfer; `started` tells whether its START left the unit. After an error other than a NACK the bus is freed and the unit
// set up again; a transfer that never started is then sent.
template <class F>
Err on_free_bus(const I2cBus& bus, uint32_t hz, F transfer) {
  static detail::StuckBus stuck;
  bool started = false;
  Err e = transfer(started);
  if (e == Err::Ok || e == Err::Nack) return stuck.works(bus.port), e;
  const bool free = detail::free_i2c_bus(I2cLines{bus});
  i2c_pads(bus);
  i2c_unit(kI2cs[bus.port], hz);
  stuck.report(bus.port, free);
  return free && !started ? transfer(started) : e;
}
}  // namespace

Err I2c::limit(uint32_t max_hz) {
  if (hz_ <= max_hz) return Err::Ok;
  hz_ = max_hz;
  return begin();   // sets the unit up again
}
Err I2c::begin() {
  if (bus_.port < 1 || bus_.port > 4) return Err::Invalid;
  if (Err e = i2c_pads(bus_); e != Err::Ok) return e;
  g_i2c_lock[bus_.port].create();
  if (bus_.port == 4) CCM->CCGR6 |= CCM_CCGR6_CG12_MASK;                   // LPI2C4 sits apart (SDK fsl_clock.h)
  else CCM->CCGR2 |= 3u << (2u * (bus_.port - 1u) + 6u);                   // CG3..CG5 = LPI2C1..3
  i2c_unit(kI2cs[bus_.port], hz_);
  return Err::Ok;
}

Err I2c::do_write(uint8_t addr, const uint8_t* data, size_t n) {
  if (bus_.port < 1 || bus_.port > 4) return Err::Invalid;
  detail::BusGuard guard(g_i2c_lock[bus_.port], 50);
  if (!guard.ok()) return Err::Busy;
  LPI2C_Type* i = kI2cs[bus_.port];
  return on_free_bus(bus_, hz_, [&](bool& started) {
    i->MSR = 0x7F00u;
    Err e = i2c_start(i, addr, false);
    for (size_t k = 0; k < n && e == Err::Ok; ++k) e = i2c_cmd(i, kCmdTx | data[k]);
    return i2c_finish(i, e, started);
  });
}

Err I2c::do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  if (bus_.port < 1 || bus_.port > 4) return Err::Invalid;
  detail::BusGuard guard(g_i2c_lock[bus_.port], 50);
  if (!guard.ok()) return Err::Busy;
  LPI2C_Type* i = kI2cs[bus_.port];
  return on_free_bus(bus_, hz_, [&](bool& started) {
    i->MSR = 0x7F00u;
    Err e = Err::Ok;
    if (wn) {
      e = i2c_start(i, addr, false);
      for (size_t k = 0; k < wn && e == Err::Ok; ++k) e = i2c_cmd(i, kCmdTx | w[k]);
    }
    if (e == Err::Ok && rn) {
      e = i2c_start(i, addr, true);   // a repeated START when bytes were written
      if (e == Err::Ok) e = i2c_rx(i, r, rn);
    }
    return i2c_finish(i, e, started);
  });
}

}  // namespace verino
#include "soft_counter.h"   // vr::Counter and vr::Encoder on the GPIO edge interrupts
namespace verino {
bool soft::level(PinId id) { return (kGpio[id >> 5]->PSR >> (id & 31u)) & 1u; }
Err soft::input(PinId id) {
  if (Err e = pad_gpio(id, kPadUp); e != Err::Ok) return e;
  NoIrq lock;
  kGpio[id >> 5]->GDIR &= ~(1u << (id & 31u));
  return Err::Ok;
}
void soft::on_edge(PinId id, void (*cb)(void*), void* ctx, uint8_t edge) { attach_gpio(uint8_t(id), cb, ctx, edge); }

// vr::Can on FlexCAN1 and FlexCAN2 (classic CAN, the 16-byte message buffers at 0x80): MB0 sends, MB1 receives
// standard frames and MB2 extended ones (both under the global mask RXMGMASK); the receive interrupt copies the frame
// out and arms the buffer again. Register fields are from MIMXRT1064.h; the root clock (VR_MCUX_CAN_CLK_HZ, 60 MHz
// assumed), the CCM gates (CCGR0 CG7/CG8 for CAN1, CG9/CG10 for CAN2, as in the SDK's fsl_clock.h) and the
// whole sequence are NOT checked on a board.
#ifndef VR_MCUX_CAN_CLK_HZ
#define VR_MCUX_CAN_CLK_HZ 60000000u
#endif
namespace {
CAN_Type* const kCan[] = {CAN1, CAN2};
Can* g_can[2] = {nullptr, nullptr};
struct CanMb {
  volatile uint32_t cs, id, w0, w1;
};
CanMb* can_mb(CAN_Type* c, uint8_t i) { return reinterpret_cast<CanMb*>(reinterpret_cast<uintptr_t>(c) + 0x80 + 16u * i); }
constexpr uint32_t kMbCode(uint32_t code) { return code << 24; }
bool can_wait(CAN_Type* c, uint32_t mask, bool set, uint32_t ms) {
  const uint32_t t = millis();
  while (((c->MCR & mask) != 0) != set) {
    if (millis() - t > ms) return false;
  }
  return true;
}
void can_arm(CAN_Type* c, bool std_on, bool ext_on) {
  CanMb* s = can_mb(c, 1);
  CanMb* e = can_mb(c, 2);
  s->cs = std_on ? kMbCode(4) : 0;
  e->cs = ext_on ? kMbCode(4) | (1u << 21) : 0;
}
void can_isr(uint8_t port) {
  CAN_Type* c = kCan[port];
  const uint32_t flags = c->IFLAG1;
  for (uint8_t i = 1; i <= 2; ++i) {
    if (!(flags & (1u << i))) continue;
    CanMb* m = can_mb(c, i);
    const uint32_t cs = m->cs;
    const uint32_t code = (cs >> 24) & 0xF;
    can::Frame f;
    const bool ide = (cs >> 21) & 1u;
    if (code == 2 || code == 6) {
      f.ext = ide;
      f.rtr = (cs >> 20) & 1u;
      f.len = uint8_t(((cs >> 16) & 0xFu) > 8 ? 8 : (cs >> 16) & 0xFu);
      const uint32_t id = m->id;
      f.id = ide ? (id & 0x1FFFFFFFu) : ((id >> 18) & 0x7FFu);
      const uint32_t w0 = m->w0, w1 = m->w1;
      for (uint8_t k = 0; k < 8; ++k) f.data[k] = uint8_t((k < 4 ? w0 : w1) >> (24 - 8 * (k & 3)));
    }
    (void)c->TIMER;   // reading the free-running timer unlocks the buffer
    c->IFLAG1 = 1u << i;
    m->cs = kMbCode(4) | (ide ? 1u << 21 : 0);
    if ((code == 2 || code == 6) && g_can[port] && g_can[port]->accepts(f)) g_can[port]->push(f);
  }
}
}  // namespace

Err Can::begin() {
  if (started_) return Err::Ok;
  if (bus_.port < 1 || bus_.port > 2 || bitrate_ == 0) return Err::Invalid;
  const uint8_t port = uint8_t(bus_.port - 1);
  CAN_Type* c = kCan[port];
  const uint8_t sig = uint8_t(bus_.port << 4);
  if (Err e = pad_route(kCanPads, "FLEXCAN", "TX", sig, bus_.tx, kPadPlain); e != Err::Ok) return e;
  if (Err e = pad_route(kCanPads, "FLEXCAN", "RX", sig | 1u, bus_.rx, kPadUp); e != Err::Ok) return e;
  CCM->CCGR0 |= 0xFu << (port == 0 ? 14 : 18);
  c->MCR &= ~CAN_MCR_MDIS_MASK;
  if (!can_wait(c, CAN_MCR_LPMACK_MASK, false, 10)) return Err::Timeout;
  c->MCR |= CAN_MCR_SOFTRST_MASK;
  if (!can_wait(c, CAN_MCR_SOFTRST_MASK, false, 10)) return Err::Timeout;
  c->MCR |= CAN_MCR_FRZ_MASK | CAN_MCR_HALT_MASK;
  if (!can_wait(c, CAN_MCR_FRZACK_MASK, true, 10)) return Err::Timeout;
  // Bit time: 1 + PROPSEG + PSEG1 + PSEG2 quanta (each field holds its length minus one), sample point near 80 %.
  uint32_t tq = 0;
  for (uint32_t n = 20; n >= 8; --n)
    if (VR_MCUX_CAN_CLK_HZ % (bitrate_ * n) == 0 && VR_MCUX_CAN_CLK_HZ / (bitrate_ * n) <= 256) { tq = n; break; }
  if (!tq) return Err::Invalid;   // no exact divider: pick another bit rate
  const uint32_t tseg1 = (tq * 8 + 5) / 10 - 1;   // PROPSEG + PSEG1 quanta
  const uint32_t prop = tseg1 / 2 > 8 ? 8 : tseg1 / 2;
  const uint32_t pseg1 = tseg1 - prop;
  const uint32_t pseg2 = tq - 1 - tseg1;
  c->CTRL1 = ((VR_MCUX_CAN_CLK_HZ / (bitrate_ * tq) - 1) << 24) | ((pseg1 - 1) << 19) | ((pseg2 - 1) << 16) |
             (prop - 1);
  c->MCR = (c->MCR & ~(CAN_MCR_MAXMB_MASK | CAN_MCR_IRMQ_MASK | CAN_MCR_RFEN_MASK)) | 15u;   // 16 buffers, no FIFO
  for (uint8_t i = 0; i < 16; ++i) *can_mb(c, i) = CanMb{0, 0, 0, 0};
  const bool want_ext = acc_mask_ == 0 || acc_ext_;
  const bool want_std = acc_mask_ == 0 || !acc_ext_;
  c->RXMGMASK = acc_mask_ == 0 ? 0 : acc_ext_ ? (acc_mask_ & 0x1FFFFFFFu) : ((acc_mask_ & 0x7FFu) << 18);
  can_arm(c, want_std, want_ext);
  if (acc_mask_ != 0) (acc_ext_ ? can_mb(c, 2) : can_mb(c, 1))->id = acc_ext_ ? (acc_id_ & 0x1FFFFFFFu) : ((acc_id_ & 0x7FFu) << 18);
  c->IFLAG1 = 0xFFFFFFFFu;
  c->IMASK1 = (1u << 1) | (1u << 2);
  g_can[port] = this;
  NVIC_SetPriority(port == 0 ? CAN1_IRQn : CAN2_IRQn, 6);
  NVIC_EnableIRQ(port == 0 ? CAN1_IRQn : CAN2_IRQn);
  c->MCR &= ~(CAN_MCR_HALT_MASK | CAN_MCR_FRZ_MASK);
  if (!can_wait(c, CAN_MCR_NOTRDY_MASK, false, 50)) return Err::Timeout;
  started_ = true;
  return Err::Ok;
}

Err Can::send(const can::Frame& f, uint32_t timeout_ms) {
  if (!started_) return Err::Invalid;
  if (f.len > 8 || f.id > (f.ext ? 0x1FFFFFFFu : 0x7FFu)) return Err::Invalid;
  CAN_Type* c = kCan[bus_.port - 1];
  if (((c->ESR1 & CAN_ESR1_FLTCONF_MASK) >> CAN_ESR1_FLTCONF_SHIFT) >= 2) return Err::Busy;   // bus-off
  CanMb* m = can_mb(c, 0);
  c->IFLAG1 = 1u;
  m->cs = kMbCode(8);   // inactive while it is filled
  m->id = f.ext ? f.id : (f.id << 18);
  uint32_t w0 = 0, w1 = 0;
  for (uint8_t k = 0; k < 8; ++k) (k < 4 ? w0 : w1) |= uint32_t(f.data[k]) << (24 - 8 * (k & 3));
  m->w0 = w0;
  m->w1 = w1;
  m->cs = kMbCode(0xC) | (f.ext ? (1u << 22) | (1u << 21) : 0) | (f.rtr ? 1u << 20 : 0) | (uint32_t(f.len) << 16);   // SRR with IDE
  const uint32_t t = millis();
  for (;;) {
    if (c->IFLAG1 & 1u) {
      c->IFLAG1 = 1u;
      return Err::Ok;
    }
    if (millis() - t > timeout_ms) {
      m->cs = kMbCode(9);   // abort: the frame would be repeated until someone acknowledges
      c->IFLAG1 = 1u;
      return ((c->ESR1 & CAN_ESR1_FLTCONF_MASK) >> CAN_ESR1_FLTCONF_SHIFT) >= 2 ? Err::Busy : Err::Timeout;
    }
  }
}

Err Can::accept(uint32_t id, uint32_t mask_, bool ext) {
  acc_id_ = id;
  acc_mask_ = mask_;
  acc_ext_ = ext;
  if (started_) {   // the buffers are armed again under the changed filter, by the same path as begin()
    started_ = false;
    return begin();
  }
  return Err::Ok;
}

can::State Can::state() {
  if (!started_) return can::State::Stopped;
  const uint32_t esr = kCan[bus_.port - 1]->ESR1;
  const uint32_t conf = (esr & CAN_ESR1_FLTCONF_MASK) >> CAN_ESR1_FLTCONF_SHIFT;
  return conf >= 2 ? can::State::BusOff : conf == 1 ? can::State::Passive : can::State::Active;
}

Err Can::recover() { return started_ ? Err::Ok : Err::Invalid; }   // FlexCAN leaves bus-off by itself (BOFFREC = 0)


namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void warn(const char* f, ...) { va_list ap; va_start(ap, f); vlog("W", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); for (;;) {} }
}  // namespace log

// Pwm on FlexPWM1..4, submodules 0..3, channels A and B (edge-aligned, INIT 0, VAL2/VAL4 0, the duty in VAL3/VAL5).
// The pad to submodule table is from the Teensy 4 core (teensy4/pwm.c, RT1062; the X channel is left out) and agrees with
// NXP's RT1064 pin data (tests/test_pins_imxrt.py); not checked on a board. In Renode Simora's
// FlexPWM model drives the pin. The FlexPWM clock is assumed to be
// VR_MCUX_PWM_CLK_HZ (default 150 MHz, the IPG clock of the SDK board setting). Pins of one submodule share its
// period: begin() with another frequency on a used submodule fails, set_hz moves both channels.
#ifndef VR_MCUX_PWM_CLK_HZ
#define VR_MCUX_PWM_CLK_HZ 150000000u
#endif
namespace {
struct PwmPad { uint8_t pin; uint8_t module; uint8_t sm; uint8_t ch; };   // ch: 0 = A, 1 = B
constexpr uint8_t gp(uint8_t inst, uint8_t bit) { return uint8_t((inst - 1u) * 32u + bit); }
constexpr PwmPad kPwmPads[] = {
    {gp(4, 4), 4, 2, 0},  {gp(4, 5), 4, 2, 1},  {gp(4, 6), 2, 0, 0},  {gp(4, 8), 2, 1, 0},  {gp(2, 10), 2, 2, 0},
    {gp(2, 17), 1, 3, 1}, {gp(2, 16), 1, 3, 0}, {gp(2, 11), 2, 2, 1}, {gp(1, 24), 4, 0, 0}, {gp(1, 25), 4, 1, 0},
    {gp(3, 18), 3, 1, 1}, {gp(4, 31), 3, 1, 0}, {gp(4, 7), 2, 0, 1},  {gp(3, 12), 1, 0, 0}, {gp(3, 13), 1, 0, 1},
    {gp(3, 14), 1, 1, 0}, {gp(3, 15), 1, 1, 1}, {gp(3, 16), 1, 2, 0}, {gp(3, 17), 1, 2, 1},
    {gp(1, 9), 2, 3, 0},  {gp(1, 10), 1, 3, 0}, {gp(1, 11), 1, 3, 1},   // Arduino D4, D5 and D2 of the EVK (NXP's pin data)
};
PWM_Type* const kPwms[] = {nullptr, PWM1, PWM2, PWM3, PWM4};
bool g_pwm_sm[5][4];

uint16_t pwm_counts(uint32_t hz, uint8_t* prsc) {
  uint32_t n = hz ? VR_MCUX_PWM_CLK_HZ / hz : 65535u;
  uint8_t p = 0;
  while (n > 65535u && p < 7) { ++p; n = (VR_MCUX_PWM_CLK_HZ >> p) / (hz ? hz : 1u); }
  if (n > 65535u) n = 65535u;
  if (n < 2u) n = 2u;
  *prsc = p;
  return uint16_t(n);
}
}  // namespace

Err Pwm::begin() {
  if (timer_ != 0xFF) return Err::Ok;
  const PwmPad* pad = nullptr;
  for (const PwmPad& a : kPwmPads)
    if (a.pin == pin_) pad = &a;
  if (!pad) {
    log::error("GPIO%u_IO%02u has no PWM output", unsigned(pin_ / 32u + 1u), unsigned(pin_ & 31u));
    return Err::Invalid;
  }
  if (hz_ == 0) return Err::Invalid;
  if (Err e = pad_route(kPwmMux, "FLEXPWM", "output", uint8_t(pad->module << 4 | pad->sm << 1 | pad->ch), pin_, kPadPlain);
      e != Err::Ok) return e;
  PWM_Type* p = kPwms[pad->module];
  uint8_t prsc = 0;
  uint16_t counts = pwm_counts(hz_, &prsc);
  if (g_pwm_sm[pad->module][pad->sm]) {
    uint8_t cur = uint8_t((p->SM[pad->sm].CTRL >> 4) & 7u);
    uint32_t have = (VR_MCUX_PWM_CLK_HZ >> cur) / (uint32_t(p->SM[pad->sm].VAL1) + 1u);
    if (have != (VR_MCUX_PWM_CLK_HZ >> prsc) / counts) {
      log::error("PWM%u submodule %u already runs at %u Hz", unsigned(pad->module), unsigned(pad->sm), unsigned(have));
      return Err::Busy;
    }
  } else {
    CCM->CCGR4 |= 3u << (2u * (pad->module - 1u) + 16u);   // CG8..CG11 = PWM1..4
    p->SM[pad->sm].CTRL = PWM_CTRL_FULL_MASK | PWM_CTRL_PRSC(prsc);
    p->SM[pad->sm].INIT = 0;
    p->SM[pad->sm].VAL0 = 0;
    p->SM[pad->sm].VAL1 = uint16_t(counts - 1u);
    p->SM[pad->sm].VAL2 = 0;
    p->SM[pad->sm].VAL3 = 0;
    p->SM[pad->sm].VAL4 = 0;
    p->SM[pad->sm].VAL5 = 0;
    p->MCTRL |= PWM_MCTRL_LDOK(1u << pad->sm);
    p->MCTRL |= PWM_MCTRL_RUN(1u << pad->sm);
    g_pwm_sm[pad->module][pad->sm] = true;
  }
  p->OUTEN |= pad->ch == 0 ? PWM_OUTEN_PWMA_EN(1u << pad->sm) : PWM_OUTEN_PWMB_EN(1u << pad->sm);
  timer_ = uint8_t(pad->module * 4u + pad->sm);
  channel_ = pad->ch;
  top_ = counts;
  return Err::Ok;
}

bool Pwm::set_duty_permille(uint16_t permille) {
  if (timer_ == 0xFF) return false;
  PWM_Type* p = kPwms[timer_ / 4u];
  const uint8_t sm = timer_ % 4u;
  if (permille > 1000u) permille = 1000u;
  uint32_t top = uint32_t(p->SM[sm].VAL1) + 1u;
  uint16_t v = uint16_t((uint32_t(permille) * top + 500u) / 1000u);
  p->MCTRL |= PWM_MCTRL_CLDOK(1u << sm);
  if (channel_ == 0) p->SM[sm].VAL3 = v; else p->SM[sm].VAL5 = v;
  p->MCTRL |= PWM_MCTRL_LDOK(1u << sm);
  return true;
}

Err Pwm::set_hz(uint32_t hz) {
  if (timer_ == 0xFF || hz == 0) return Err::Invalid;
  PWM_Type* p = kPwms[timer_ / 4u];
  const uint8_t sm = timer_ % 4u;
  uint8_t prsc = 0;
  uint16_t counts = pwm_counts(hz, &prsc);
  uint32_t old = uint32_t(p->SM[sm].VAL1) + 1u;
  p->MCTRL |= PWM_MCTRL_CLDOK(1u << sm);
  p->SM[sm].CTRL = PWM_CTRL_FULL_MASK | PWM_CTRL_PRSC(prsc);
  p->SM[sm].VAL1 = uint16_t(counts - 1u);
  p->SM[sm].VAL3 = uint16_t(uint32_t(p->SM[sm].VAL3) * counts / old);   // both channels keep their duty
  p->SM[sm].VAL5 = uint16_t(uint32_t(p->SM[sm].VAL5) * counts / old);
  p->MCTRL |= PWM_MCTRL_LDOK(1u << sm);
  hz_ = hz;
  top_ = counts;
  return Err::Ok;
}

#if VR_RTOS
void detail::rtos_locks_create() { g_log_lock.create(); g_adc_lock.create(); }
#endif
namespace detail {
void log_raw(const char* s, size_t n) { log_write(s, n); }   // Arduino layer: Serial
void system_init() {
  pad_route(kUartPads, "LPUART", "TX", VR_LOG_UART_PORT << 4, VR_LOG_TX_PIN, kPadPlain);
  LPUART_Type* u = kUarts[VR_LOG_UART_PORT];
  u->CTRL = 0;
  u->BAUD = lpuart_baud(u->BAUD, (VR_MCUX_UART_CLK_HZ + 8u * 115200u) / (16u * 115200u));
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
extern "C" void LPUART1_IRQHandler() { verino::uart_isr(1); }
extern "C" void LPUART2_IRQHandler() { verino::uart_isr(2); }
extern "C" void LPUART3_IRQHandler() { verino::uart_isr(3); }
extern "C" void LPUART4_IRQHandler() { verino::uart_isr(4); }
extern "C" void LPUART5_IRQHandler() { verino::uart_isr(5); }
extern "C" void LPUART6_IRQHandler() { verino::uart_isr(6); }
extern "C" void LPUART7_IRQHandler() { verino::uart_isr(7); }
extern "C" void LPUART8_IRQHandler() { verino::uart_isr(8); }
#if VR_RTOS_KERNEL
extern "C" void xPortSysTickHandler(void);
extern "C" void SysTick_Handler() {
  ++verino::g_ms;
  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) xPortSysTickHandler();
}
#else
extern "C" void SysTick_Handler() { ++verino::g_ms; }
#endif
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
extern "C" void CAN1_IRQHandler() { verino::can_isr(0); }
extern "C" void CAN2_IRQHandler() { verino::can_isr(1); }
extern "C" void GPT1_IRQHandler() { verino::timer_isr(0); }
extern "C" void PIT_IRQHandler() { verino::stream_isr(); }
extern "C" void GPT2_IRQHandler() { verino::timer_isr(1); }

// ---- wall clock and chip ID, for vr::net (backends/stm32_net.ipp); time() and gettimeofday() read the clock through newlib ----
namespace verino::detail {
namespace {
WallClock g_wall;
struct IrqOff {
  uint32_t was = __get_PRIMASK();
  IrqOff() { __disable_irq(); }
  ~IrqOff() { __set_PRIMASK(was); }
};
}  // namespace
void set_wall_clock_ms(int64_t unix_ms) {
  IrqOff lock;
  g_wall.set(unix_ms, millis());
}
int64_t wall_clock_ms() {
  IrqOff lock;
  return g_wall.read(millis());
}
uint32_t device_id(int word) {
  CCM->CCGR2 |= CCM_CCGR2_CG6_MASK;   // OCOTP; the fuse shadow registers of the 64-bit unique ID
  return (word & 1) ? OCOTP->CFG1 : OCOTP->CFG0;
}
}  // namespace verino::detail

extern "C" int _gettimeofday(struct timeval* tv, void*) {
  if (tv) {
    const int64_t ms = verino::detail::wall_clock_ms();
    tv->tv_sec = time_t(ms / 1000);
    tv->tv_usec = suseconds_t((ms % 1000) * 1000);
  }
  return 0;
}
#endif
