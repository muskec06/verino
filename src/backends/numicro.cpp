// Nuvoton NuMicro M031/M032 backend (change note 0037, Cortex-M0), straight on the registers of chipdata/nuvoton/m031/include.
// Facts from those headers and the M031/M032 Technical Reference Manual rev 2.02; checked in Simora (Renode) only, NOT on a board. Apache-2.0.
//
// PinId = port * 16 + pin, as on STM32: PB14 is 30. Bus numbers are Nuvoton's and start at 0.
//   Clock: the internal 48 MHz oscillator (HIRC) for the core, the UARTs and the timers; no crystal is needed.
//   SysTick: millis() and micros().   TIMER0..3: vr::Timer.   Up to 8 pin interrupts.
//   The pins have no pull resistors to switch on, only the quasi-bidirectional mode, whose weak pull-up holds a pin that is written high:
//   InputPullup is that mode; InputPulldown is Err::Invalid; OpenDrain and I2c need their resistors outside.
//   I2c on I2C0 and I2C1, Spi on SPI0, both polled. Not used: QSPI0 (the M031 with 256 KB and more has it) and the USCI units.
//   AnalogIn and AnalogStream on the ADC (PB0..PB15), against AVDD, 3.3 V assumed; the stream takes a timer and PDMA channel 0.
//   Pwm on PWM0 and PWM1: three frequencies each, two pins to a frequency (channels 0 and 1, 2 and 3, 4 and 5). Not used: BPWM0, BPWM1.
//   Counter and Encoder count pin interrupts (soft_counter.h).
//   vr::Settings in the last 16 KB of the flash; vr::watchdog on the WDT; vr::sleep is Power-down mode with a timer on the 38.4 kHz oscillator.
// Build flags: VR_LOG_UART_PORT, VR_LOG_TX_PIN (console) and VR_NUMICRO_UARTS (UARTs of the part), from chipdata/families.json.
#if defined(VR_BACKEND_NUMICRO)
#include "verino.h"
#include "NuMicro.h"
#include "verino_sleep.h"
#include "verino_watchdog.h"
#include "clock64.h"
#include "i2c_free.h"
#include "rtos_lock.h"
#include "wall_clock.h"
#include "numicro_pins.h"

#include <stdarg.h>
#include <sys/time.h>

#ifndef VR_LOG_UART_PORT
#define VR_LOG_UART_PORT 0
#endif
#ifndef VR_LOG_TX_PIN
#define VR_LOG_TX_PIN 29   // PB13
#endif
#ifndef VR_NUMICRO_UARTS
#define VR_NUMICRO_UARTS 3
#endif
#ifndef VR_NUMICRO_TIMERS
#define VR_NUMICRO_TIMERS 4   // two on the M031 with 16 and 32 KB
#endif
#ifndef VR_ANALOG_STREAM_SAMPLES
#define VR_ANALOG_STREAM_SAMPLES 256
#endif
static_assert(VR_ANALOG_STREAM_SAMPLES >= 16 && VR_ANALOG_STREAM_SAMPLES <= 4096, "VR_ANALOG_STREAM_SAMPLES: 16 .. 4096");
#ifndef VR_UART_RX_BUFFER
#define VR_UART_RX_BUFFER 256
#endif
static_assert(VR_UART_RX_BUFFER >= 16 && VR_UART_RX_BUFFER <= 4096, "VR_UART_RX_BUFFER: 16 .. 4096 bytes");
static_assert(VR_NUMICRO_UARTS >= 1 && VR_NUMICRO_UARTS <= 8 && VR_LOG_UART_PORT < VR_NUMICRO_UARTS, "VR_NUMICRO_UARTS: 1 .. 8, with the console");

#if VR_RTOS_KERNEL
extern "C" void xPortSysTickHandler(void);
#endif
namespace verino {
namespace {
detail::BusLock g_log_lock;   // empty without FreeRTOS
constexpr uint32_t kClock = 48000000u, kReload = kClock / 1000u - 1u;
volatile uint32_t g_ms = 0;

// SysTick time base, as on STM32 (stm32_common.cpp): while interrupts are off (vr::NoIrq) g_ms stops and SysTick keeps wrapping. A down-counter
// that jumped up by more than half its period since the last look has wrapped; the outermost NoIrq hands those wraps to g_ms.
struct {
  uint32_t ms = 0, val = kReload, wraps = 0;   // val: the full period, or the first look takes the start for a wrap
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
// n / 48 without a division: the Cortex-M0 has none. Exact for every n below 2^16.
constexpr uint32_t clocks_to_us(uint32_t n) { return (n * 43691u) >> 21; }
static_assert(kReload < 65536u && clocks_to_us(kReload) == 999u && clocks_to_us(47u) == 0u && clocks_to_us(48u) == 1u && clocks_to_us(47951u) == 998u);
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
  const uint32_t us = (g_st.ms + g_st.wraps) * 1000u + clocks_to_us(kReload - g_st.val);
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
// At least `ms` (change note 0008): the first tick may come at once, so one more is waited.
void delay_ms(uint32_t ms) {
#if VR_RTOS
  if (detail::rtos_running()) {   // the other tasks run meanwhile
    const uint32_t t0 = millis(), want = ms < 0xFFFFFFFFu ? ms + 1u : ms;
    for (uint32_t done; (done = millis() - t0) < want;) vTaskDelay(TickType_t(want - done));
    return;
  }
#endif
  const uint32_t t0 = millis();
  const uint32_t want = ms < 0xFFFFFFFFu ? ms + 1u : ms;
  while (millis() - t0 < want) __WFI();
}
void delay_us(uint32_t us) {
  const uint32_t t0 = micros();
  while (micros() - t0 < us) {
  }
}

// ---- pins ----
namespace {
enum GpioMode : uint32_t { kIn = 0, kPushPull = 1, kOpenDrain = 2, kQuasi = 3 };
constexpr bool pin_ok(PinId id) { return id < 128; }   // PA0..PH15
GPIO_T* port_of(PinId id) { return reinterpret_cast<GPIO_T*>(GPIO_BASE + (id >> 4) * 0x40u); }
volatile uint32_t& line_of(PinId id) { return GPIO_PIN_DATA(id >> 4, id & 15u); }   // one pin, without a read-modify-write
char letter(PinId id) { return char('A' + (id >> 4)); }

void pin_function(PinId id, uint32_t mfp) {   // SYS->GPA_MFPL .. GPH_MFPH, four bits a pin
  NoIrq lock;
  volatile uint32_t& reg = (&SYS->GPA_MFPL)[id >> 3];
  const uint32_t at = (id & 7u) * 4u;
  reg = (reg & ~(15u << at)) | mfp << at;
}
void pin_mode(PinId id, GpioMode mode) {
  NoIrq lock;
  const uint32_t at = (id & 15u) * 2u;
  port_of(id)->MODE = (port_of(id)->MODE & ~(3u << at)) | mode << at;
}
void pin_pullup(PinId id) {
  line_of(id) = 1;
  pin_mode(id, kQuasi);
}
bool is_output(PinId id) { return (port_of(id)->MODE >> (id & 15u) * 2u & 3u) == kPushPull && ((&SYS->GPA_MFPL)[id >> 3] >> (id & 7u) * 4u & 15u) == 0; }

template <size_t N>
Err pin_route(const PinRoute (&table)[N], const char* unit, const char* role, uint8_t signal, PinId pin) {
  if (pin == kNoPin) return Err::Ok;
  for (const PinRoute& r : table)
    if (r.pin == pin && r.signal == signal) {
      pin_function(pin, r.mfp);
      return Err::Ok;
    }
  if (!pin_ok(pin)) log::error("pin %u: no such pin", unsigned(pin));
  else log::error("P%c%u does not carry %s%u %s", letter(pin), unsigned(pin & 15u), unit, unsigned(signal >> 4), role);
  return Err::Invalid;
}
}  // namespace

Err Pin::begin() {
  if (!pin_ok(id_)) return Err::Invalid;
  switch (mode_) {
    case Output:
      if (!is_output(id_)) line_of(id_) = 0;   // the chip resets its output latches to 1; an output starts low, as on the other chips
      pin_mode(id_, kPushPull);
      break;
    case Input: pin_mode(id_, kIn); break;
    case InputPullup: pin_pullup(id_); break;
    case InputPulldown:
      log::error("P%c%u: this chip has no pull-down; use a resistor and vr::Input", letter(id_), unsigned(id_ & 15u));
      return Err::Invalid;
    case OpenDrain:
      line_of(id_) = 1;
      pin_mode(id_, kOpenDrain);
      break;
  }
  pin_function(id_, 0);
  return Err::Ok;
}
void Pin::high() { line_of(id_) = 1; }
void Pin::low() { line_of(id_) = 0; }
void Pin::toggle() { line_of(id_) = port_of(id_)->DOUT >> (id_ & 15u) & 1u ? 0 : 1; }
bool Pin::read() const { return line_of(id_) & 1u; }

namespace {
struct PinIsr {
  Pin::Callback cb;
  void* ctx;
  uint8_t id;
};
constexpr uint8_t kPinIsrs = 8;
PinIsr g_pin_isr[kPinIsrs];
struct {
  uint8_t id = 0xFF;       // a pin that ends a sleep, by its level
  bool woke = false, quiet = false;   // quiet: its own callback did not ask for this edge
} volatile g_wake_pin;
void gpio_isr(uint8_t ports) {   // bit n: port n belongs to this interrupt
  for (uint8_t port = 0; port < 8; ++port) {
    if (!(ports >> port & 1u)) continue;
    GPIO_T* g = port_of(PinId(port << 4));
    const uint32_t pending = g->INTSRC;
    if (!pending) continue;
    const uint8_t w = g_wake_pin.id;
    const bool woke = (w >> 4) == port && (pending >> (w & 15u) & 1u);
    if (woke) {
      g->INTEN &= ~(0x10001u << (w & 15u));   // a level goes on asking
      g_wake_pin.woke = true;
    }
    g->INTSRC = pending;
    for (const PinIsr& p : g_pin_isr)
      if (p.cb && !(woke && p.id == w && g_wake_pin.quiet) && (p.id >> 4) == port && (pending >> (p.id & 15u) & 1u)) p.cb(p.ctx);
  }
}

void pin_attach(PinId id, Pin::Callback cb, void* ctx, uint8_t edge) {   // edge: 0 falling, 1 rising, 2 both
  if (!pin_ok(id)) return;
  uint8_t slot = 0xFF;
  for (uint8_t i = 0; i < kPinIsrs; ++i)
    if (g_pin_isr[i].cb && g_pin_isr[i].id == id) slot = i;
  for (uint8_t i = 0; cb && slot == 0xFF && i < kPinIsrs; ++i)
    if (!g_pin_isr[i].cb) slot = i;
  if (slot == 0xFF) {
    if (cb) log::error("P%c%u: all %u pin interrupts are in use", letter(id), unsigned(id & 15u), unsigned(kPinIsrs));
    return;
  }
  GPIO_T* g = port_of(id);
  const uint32_t bit = 1u << (id & 15u);
  {
    NoIrq lock;
    g->INTEN &= ~(bit | bit << 16);   // low half: falling, high half: rising
    g_pin_isr[slot] = {cb, ctx, id};
    if (!cb) return;
    g->INTTYPE &= ~bit;               // edges
    g->INTSRC = bit;
    g->INTEN |= (edge != 1 ? bit : 0) | (edge != 0 ? bit << 16 : 0);
  }
  const uint8_t port = id >> 4;
  const IRQn_Type irq = port >= 2 && port <= 5 ? GPIO_PCPDPEPF_IRQn : GPIO_PAPBPGPH_IRQn;
  NVIC_SetPriority(irq, 2);
  NVIC_EnableIRQ(irq);
}
}  // namespace
void Pin::attach(Callback cb, void* ctx, uint8_t edge) { pin_attach(id_, cb, ctx, edge); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }

// ---- vr::Timer on TIMER0..3 in periodic mode: the 24-bit counter starts again at the compare value, so no period is lost ----
namespace {
struct TimerSlot {
  Timer::Callback cb;
  void* ctx;
};
TimerSlot g_timer[4];
uint8_t g_timers_taken = 0;   // bit n: TIMERn
uint8_t timer_take() {        // the lowest free one, 0xFF when there is none
  for (uint8_t i = 0; i < VR_NUMICRO_TIMERS; ++i)
    if (!(g_timers_taken >> i & 1u)) {
      g_timers_taken = uint8_t(g_timers_taken | 1u << i);
      return i;
    }
  return 0xFF;
}
TIMER_T* timer_of(uint8_t i) { return reinterpret_cast<TIMER_T*>((i < 2 ? TIMER0_BASE : TIMER2_BASE) + (i & 1u) * 0x20u); }
void timer_isr(uint8_t i) {
  timer_of(i)->INTSTS = TIMER_INTSTS_TIF_Msk;
  if (g_timer[i].cb) g_timer[i].cb(g_timer[i].ctx);
}
void timer_setup(uint8_t i, uint32_t hz, uint32_t ctl) {   // periodic, not started
  const uint32_t clocks = (kClock + hz / 2u) / hz, prescale = clocks >> 24;   // 1 Hz: 48 000 000 / 3 fits the 24-bit counter
  CLK->APBCLK0 |= CLK_APBCLK0_TMR0CKEN_Msk << i;
  CLK->CLKSEL1 |= CLK_CLKSEL1_TMR0SEL_Msk << (i * 4u);   // 7: HIRC
  TIMER_T* t = timer_of(i);
  t->CTL = TIMER_CTL_RSTCNT_Msk;
  t->CMP = clocks / (prescale + 1u);
  t->INTSTS = TIMER_INTSTS_TIF_Msk;
  t->CTL = ctl | TIMER_PERIODIC_MODE | prescale;
}
}  // namespace

Err Timer::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 100000u) return Err::Invalid;
  const uint8_t i = timer_take();
  if (i == 0xFF) return Err::Busy;
  g_timer[i] = {cb_, ctx_};
  TIMER_T* t = timer_of(i);
  timer_setup(i, hz_, TIMER_CTL_INTEN_Msk);
  unit_ = i;
  const IRQn_Type irq = IRQn_Type(TMR0_IRQn + i);
  NVIC_SetPriority(irq, 1);
  NVIC_EnableIRQ(irq);
  t->CTL |= TIMER_CTL_CNTEN_Msk;
  return Err::Ok;
}
void Timer::stop() {
  if (unit_ != 0xFF) timer_of(unit_)->CTL &= ~TIMER_CTL_CNTEN_Msk;
}
void Timer::start() {
  if (unit_ == 0xFF) return;
  TIMER_T* t = timer_of(unit_);
  t->CTL |= TIMER_CTL_RSTCNT_Msk;   // a full period; the bit also clears CNTEN and then itself
  for (uint8_t n = 0; n < 100 && (t->CTL & (TIMER_CTL_RSTCNT_Msk | TIMER_CTL_ACTSTS_Msk)); ++n) {
  }
  t->INTSTS = TIMER_INTSTS_TIF_Msk;
  t->CTL |= TIMER_CTL_CNTEN_Msk;
}

// ---- Uart on UART0..7: writes fill the FIFO (16 bytes), an interrupt puts what arrives into a ring ----
namespace {
UART_T* uart_of(uint8_t port) { return reinterpret_cast<UART_T*>(UART0_BASE + port * 0x1000u); }
struct Ring {
  volatile uint8_t buf[VR_UART_RX_BUFFER];
  volatile uint16_t head, tail;
};
Ring g_rings[VR_NUMICRO_UARTS];
bool g_uart_open[VR_NUMICRO_UARTS];
uint32_t g_uart_byte_us[VR_NUMICRO_UARTS];
void (*g_uart_isr)(uint8_t) = nullptr;   // set by the first Uart: a program with the console only keeps no rings

void uart_isr(uint8_t port) {
  if (port >= VR_NUMICRO_UARTS || !g_uart_open[port]) return;
  UART_T* u = uart_of(port);
  Ring& r = g_rings[port];
  u->FIFOSTS = u->FIFOSTS & (UART_FIFOSTS_BIF_Msk | UART_FIFOSTS_FEF_Msk | UART_FIFOSTS_PEF_Msk | UART_FIFOSTS_RXOVIF_Msk);
  while (!(u->FIFOSTS & UART_FIFOSTS_RXEMPTY_Msk)) {
    const uint8_t c = uint8_t(u->DAT);
    const uint16_t next = uint16_t(r.head + 1u == VR_UART_RX_BUFFER ? 0 : r.head + 1u);
    if (next != r.tail) {   // a full ring drops the byte
      r.buf[r.head] = c;
      r.head = next;
    }
  }
}

size_t uart_tx(uint8_t port, const uint8_t* d, size_t n) {
  UART_T* u = uart_of(port);
  for (size_t i = 0; i < n; ++i) {
    if (u->FIFOSTS & UART_FIFOSTS_TXFULL_Msk) {
      const uint32_t t0 = micros();
      while (u->FIFOSTS & UART_FIFOSTS_TXFULL_Msk)
        if (micros() - t0 > 2u * g_uart_byte_us[port] + 1000u) return i;
    }
    u->DAT = d[i];
  }
  return n;
}

Err uart_open(uint8_t port, PinId tx, PinId rx, uint32_t baud) {
  const uint32_t div = (kClock + baud / 2u) / baud;   // mode 2: baud = clock / (BRD + 2)
  if (div < 11u || div > 0xFFFFu) {                   // above 11 clocks a bit the rate is off by less than 5 %
    log::error("UART%u: %u baud is out of range", unsigned(port), unsigned(baud));
    return Err::Invalid;
  }
  static constexpr uint8_t kSel[] = {CLK_CLKSEL1_UART0SEL_Pos, CLK_CLKSEL1_UART1SEL_Pos, CLK_CLKSEL3_UART2SEL_Pos, CLK_CLKSEL3_UART3SEL_Pos,
                                     CLK_CLKSEL3_UART4SEL_Pos, CLK_CLKSEL3_UART5SEL_Pos, CLK_CLKSEL3_UART6SEL_Pos, CLK_CLKSEL3_UART7SEL_Pos};
  volatile uint32_t& sel = port < 2 ? CLK->CLKSEL1 : CLK->CLKSEL3;
  sel = (sel & ~(7u << kSel[port])) | 3u << kSel[port];   // HIRC
  CLK->APBCLK0 |= CLK_APBCLK0_UART0CKEN_Msk << port;
  UART_T* u = uart_of(port);
  Err e = pin_route(kUartPins, "UART", "TXD", uint8_t(port << 4), tx);
  if (e == Err::Ok) e = pin_route(kUartPins, "UART", "RXD", uint8_t(port << 4 | 1), rx);
  if (e != Err::Ok) return e;
  u->FUNCSEL = 0;
  u->LINE = UART_WORD_LEN_8;
  u->FIFO = UART_FIFO_RXRST_Msk | UART_FIFO_TXRST_Msk;   // an interrupt from the first byte on
  u->BAUD = UART_BAUD_MODE2 | (div - 2u);
  g_uart_byte_us[port] = 10000000u / baud + 1u;
  g_uart_open[port] = true;
  return Err::Ok;
}
}  // namespace

Err Uart::begin() {
  if (bus_.port >= VR_NUMICRO_UARTS || baud_ == 0) return Err::Invalid;
  if (g_uart_open[bus_.port] && bus_.port != VR_LOG_UART_PORT) return Err::Ok;
  const Err e = uart_open(bus_.port, bus_.tx, bus_.rx, baud_);
  if (e != Err::Ok || bus_.rx == kNoPin) return e;
  static constexpr IRQn_Type kIrq[] = {UART02_IRQn, UART13_IRQn, UART02_IRQn, UART13_IRQn, UART46_IRQn, UART57_IRQn, UART46_IRQn, UART57_IRQn};
  g_uart_isr = uart_isr;
  uart_of(bus_.port)->INTEN = UART_INTEN_RDAIEN_Msk;
  NVIC_SetPriority(kIrq[bus_.port], 2);
  NVIC_EnableIRQ(kIrq[bus_.port]);
  return Err::Ok;
}
size_t Uart::write(const uint8_t* d, size_t n) { return bus_.port >= VR_NUMICRO_UARTS || !g_uart_open[bus_.port] ? 0 : uart_tx(bus_.port, d, n); }
Err Uart::flush(uint32_t timeout_ms) {
  if (bus_.port >= VR_NUMICRO_UARTS || !g_uart_open[bus_.port]) return Err::Invalid;
  const uint32_t t0 = millis();
  while (!(uart_of(bus_.port)->FIFOSTS & UART_FIFOSTS_TXEMPTYF_Msk))   // set after the last stop bit
    if (millis() - t0 > timeout_ms) return Err::Timeout;
  return Err::Ok;
}
size_t Uart::available() {
  if (bus_.port >= VR_NUMICRO_UARTS) return 0;
  const Ring& r = g_rings[bus_.port];
  const int32_t n = int32_t(r.head) - int32_t(r.tail);
  return size_t(n < 0 ? n + VR_UART_RX_BUFFER : n);
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  if (bus_.port >= VR_NUMICRO_UARTS) return 0;
  Ring& r = g_rings[bus_.port];
  const uint32_t t0 = millis();
  size_t k = 0;
  while (k < n) {
    if (r.tail != r.head) {
      buf[k++] = r.buf[r.tail];
      r.tail = uint16_t(r.tail + 1u == VR_UART_RX_BUFFER ? 0 : r.tail + 1u);
    } else if (millis() - t0 >= timeout_ms) {
      break;
    }
  }
  return k;
}

// ---- I2c on I2C0 and I2C1, master, polled: after each step the unit sets SI and says in STATUS0 what happened ----
namespace {
constexpr uint32_t kI2cWaitUs = 25000;   // the longest a part may stretch the clock (as SMBus: 25 ms)
I2C_T* i2c_of(uint8_t port) { return port ? I2C1 : I2C0; }

Err i2c_pins(const I2cBus& b) {   // the unit drives its pins as open drain
  const Err e = pin_route(kI2cPins, "I2C", "SDA", uint8_t(b.port << 4), b.sda);
  return e != Err::Ok ? e : pin_route(kI2cPins, "I2C", "SCL", uint8_t(b.port << 4 | 1), b.scl);
}
void i2c_unit(uint8_t port, uint32_t hz) {
  NoIrq lock;   // the registers are shared with the other units
  CLK->APBCLK0 |= CLK_APBCLK0_I2C0CKEN_Msk << port;
  SYS->IPRST1 |= SYS_IPRST1_I2C0RST_Msk << port;
  SYS->IPRST1 &= ~(SYS_IPRST1_I2C0RST_Msk << port);
  const uint32_t want = 4u * (hz < 1000000u ? hz : 1000000u);   // SCL = PCLK / (4 * (CLKDIV + 1)); at most 1 MHz, never faster than asked
  const uint32_t div = (kClock + want - 1u) / want - 1u;
  I2C_T* u = i2c_of(port);
  u->CLKDIV = div < 0x3FFu ? div : 0x3FFu;
  u->CTL0 = I2C_CTL0_I2CEN_Msk;
}

struct I2cStep {
  I2C_T* u;
  bool started = false;   // the START left the unit
  // Clears SI, which starts the next step; then waits for its end. STATUS0, or -1 when nothing came.
  int go(uint32_t bits) {
    u->CTL0 = I2C_CTL0_I2CEN_Msk | I2C_CTL0_SI_Msk | bits;
    const uint32_t t0 = micros();
    while (!(u->CTL0 & I2C_CTL0_SI_Msk))
      if (micros() - t0 > kI2cWaitUs) return -1;
    return int(u->STATUS0 & 0xFFu);
  }
  static Err bad(int status) {
    if (status < 0) return Err::Timeout;
    return status == 0x20 || status == 0x30 || status == 0x48 ? Err::Nack : Err::Busy;   // the rest: 0x38 another master, 0x00 a broken frame
  }
  Err start(uint8_t addr, bool read) {
    int s = go(I2C_CTL0_STA_Msk);
    if (s != 0x08 && s != 0x10) return bad(s);
    started = true;
    u->DAT = uint32_t(addr) << 1 | (read ? 1u : 0u);
    s = go(0);
    return s == (read ? 0x40 : 0x18) ? Err::Ok : bad(s);
  }
  Err send(const uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      u->DAT = d[i];
      if (const int s = go(0); s != 0x28) return bad(s);
    }
    return Err::Ok;
  }
  Err receive(uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      const bool more = i + 1 < n;   // every byte but the last is acknowledged
      if (const int s = go(more ? I2C_CTL0_AA_Msk : 0); s != (more ? 0x50 : 0x58)) return bad(s);
      d[i] = uint8_t(u->DAT);
    }
    return Err::Ok;
  }
  Err stop(Err e) {   // after a good transfer or a NACK
    u->CTL0 = I2C_CTL0_I2CEN_Msk | I2C_CTL0_SI_Msk | I2C_CTL0_STO_Msk;
    const uint32_t t0 = micros();
    while (u->CTL0 & I2C_CTL0_STO_Msk)
      if (micros() - t0 > kI2cWaitUs) return Err::Timeout;
    return e;
  }
};

struct I2cLines {   // SDA and SCL as open-drain pins
  PinId da, cl;
  explicit I2cLines(const I2cBus& b) : da(b.sda), cl(b.scl) {
    for (PinId p : {da, cl}) {
      line_of(p) = 1;
      pin_mode(p, kOpenDrain);
      pin_function(p, 0);
    }
  }
  void scl(bool high) { line_of(cl) = high; }
  void sda(bool high) { line_of(da) = high; }
  bool sda_high() const { return line_of(da) & 1u; }
};
detail::BusLock g_i2c_lock[2];
detail::StuckBus g_i2c_stuck;

// One transfer. After an error other than a NACK the bus is freed and the unit set up again; a transfer that never started is then sent.
Err i2c_transfer(const I2cBus& bus, uint32_t hz, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, bool writes) {
  if (bus.port > 1 || bus.sda == kNoPin || bus.scl == kNoPin) return Err::Invalid;
  detail::BusGuard guard(g_i2c_lock[bus.port], 50);
  if (!guard.ok()) return Err::Busy;
  for (bool again = false;; again = true) {
    I2cStep i{i2c_of(bus.port)};
    Err e = Err::Ok;
    if (writes) {
      e = i.start(addr, false);
      if (e == Err::Ok) e = i.send(w, wn);
    }
    if (e == Err::Ok && rn) {   // a repeated START when bytes were written
      e = i.start(addr, true);
      if (e == Err::Ok) e = i.receive(r, rn);
    }
    if ((e == Err::Ok || e == Err::Nack) && i.started) e = i.stop(e);
    if (e == Err::Ok || e == Err::Nack) {
      g_i2c_stuck.works(bus.port);
      return e;
    }
    if (again) return e;
    const bool free = detail::free_i2c_bus(I2cLines{bus});
    i2c_pins(bus);
    i2c_unit(bus.port, hz);
    g_i2c_stuck.report(bus.port, free);
    if (!free || i.started) return e;
  }
}
}  // namespace

Err I2c::limit(uint32_t max_hz) {
  if (hz_ <= max_hz) return Err::Ok;
  hz_ = max_hz;
  return begin();   // sets the unit up again
}
Err I2c::begin() {
  if (bus_.port > 1 || hz_ == 0) return Err::Invalid;
  if (Err e = i2c_pins(bus_); e != Err::Ok) return e;
  g_i2c_lock[bus_.port].create();
  i2c_unit(bus_.port, hz_);
  return Err::Ok;
}
Err I2c::do_write(uint8_t addr, const uint8_t* data, size_t n) { return i2c_transfer(bus_, hz_, addr, data, n, nullptr, 0, true); }
Err I2c::do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  return i2c_transfer(bus_, hz_, addr, w, wn, r, rn, wn != 0);
}

// ---- Spi on SPI0, master, bytes, polled through the FIFO (eight words); chip select is a GPIO ----
namespace {
constexpr uint32_t kSpiMaxHz = 24000000u;   // data sheet rev 2.01, table 8.6-1
detail::BusLock g_spi_lock;
bool spi_wait(uint32_t mask, uint32_t want) {
  const uint32_t t0 = micros();
  while ((SPI0->STATUS & mask) != want)
    if (micros() - t0 > 25000u) return false;   // a byte at the slowest clock (94 kHz) takes 85 us
  return true;
}
}  // namespace

Err Spi::begin() {
  if (bus_.port != 0) return Err::Invalid;
  if (Err e = pin_route(kSpiPins, "SPI", "CLK", 0, bus_.sck); e != Err::Ok) return e;
  if (Err e = pin_route(kSpiPins, "SPI", "MOSI", 1, bus_.mosi); e != Err::Ok) return e;
  if (Err e = pin_route(kSpiPins, "SPI", "MISO", 2, bus_.miso); e != Err::Ok) return e;
  g_spi_lock.create();
  NoIrq lock;
  CLK->CLKSEL2 = (CLK->CLKSEL2 & ~CLK_CLKSEL2_SPI0SEL_Msk) | CLK_CLKSEL2_SPI0SEL_PCLK1;   // 48 MHz, the core's own clock
  CLK->APBCLK0 |= CLK_APBCLK0_SPI0CKEN_Msk;
  SYS->IPRST1 |= SYS_IPRST1_SPI0RST_Msk;
  SYS->IPRST1 &= ~SYS_IPRST1_SPI0RST_Msk;
  return Err::Ok;
}

Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, bool duplex) {
  if (bus_.port != 0 || hz == 0 || (cs != kNoPin && !pin_ok(cs))) return Err::Invalid;
  detail::BusGuard guard(g_spi_lock, 50);   // one CS cycle per task at a time
  if (!guard.ok()) return Err::Busy;
  if (hz > kSpiMaxHz) hz = kSpiMaxHz;
  // Data changes on the edge that the mode does not sample on: the falling one for modes 0 and 3.
  static constexpr uint32_t kMode[4] = {SPI_CTL_TXNEG_Msk, SPI_CTL_RXNEG_Msk, SPI_CTL_CLKPOL_Msk | SPI_CTL_RXNEG_Msk, SPI_CTL_CLKPOL_Msk | SPI_CTL_TXNEG_Msk};
  const uint32_t ctl = kMode[mode & 3u] | 8u << SPI_CTL_DWIDTH_Pos;   // SUSPITV 0: no pause but half a clock between bytes
  uint32_t div = (kClock + hz - 1u) / hz - 1u;                         // never faster than asked
  if (div > 0x1FFu) div = 0x1FFu;
  if (SPI0->CTL != (ctl | SPI_CTL_SPIEN_Msk) || SPI0->CLKDIV != div) {   // both only while the unit is off
    SPI0->CTL = ctl;
    if (!spi_wait(SPI_STATUS_SPIENSTS_Msk, 0)) return Err::Timeout;
    SPI0->CLKDIV = div;
    SPI0->CTL = ctl | SPI_CTL_SPIEN_Msk;
    if (!spi_wait(SPI_STATUS_SPIENSTS_Msk, SPI_STATUS_SPIENSTS_Msk)) return Err::Timeout;
  }
  if (cs != kNoPin) {
    if (!is_output(cs)) {   // idle high before the first select
      line_of(cs) = 1;
      pin_mode(cs, kPushPull);
      pin_function(cs, 0);
    }
    line_of(cs) = 0;
  }
  Err e = Err::Ok;
  const size_t total = duplex ? wn : wn + rn;
  size_t out = 0, in = 0;
  uint32_t t0 = micros();
  while (in < total) {
    if (out < total && out - in < 8u) {   // no more on the way than the receive FIFO holds
      SPI0->TX = out < wn && w ? w[out] : 0u;
      ++out;
    }
    if (!(SPI0->STATUS & SPI_STATUS_RXEMPTY_Msk)) {
      const uint8_t b = uint8_t(SPI0->RX);
      if (r && duplex) r[in] = b;
      else if (r && in >= wn) r[in - wn] = b;
      ++in;
      t0 = micros();
    } else if (micros() - t0 > 25000u) {
      e = Err::Timeout;
      break;
    }
  }
  if (e == Err::Ok && !spi_wait(SPI_STATUS_BUSY_Msk, 0)) e = Err::Timeout;
  if (cs != kNoPin) line_of(cs) = 1;
  if (e != Err::Ok) {   // what is still in the FIFOs must not reach the next transfer
    NoIrq lock;
    SYS->IPRST1 |= SYS_IPRST1_SPI0RST_Msk;
    SYS->IPRST1 &= ~SYS_IPRST1_SPI0RST_Msk;
  }
  return e;
}

// ---- AnalogIn, AnalogStream on the ADC: 12 bit, 24 MHz, single conversions ----
namespace {
constexpr uint32_t kAdcClock = kClock / 2u;   // the data sheet allows 4 .. 34 MHz
constexpr uint32_t kAdcClocks = 17u, kAdcLonger = 71u;   // one conversion; more sampling time for AnalogIn: 3.7 us in all, for sources of some 10 kOhm
detail::BusLock g_adc_lock;
bool g_adc_on = false, g_adc_stream = false;

bool adc_wait(volatile uint32_t& reg, uint32_t bit) {
  const uint32_t t0 = micros();
  while (!(reg & bit))
    if (micros() - t0 > 1000u) return false;
  return true;
}

Err adc_open(PinId pin, uint8_t* channel) {
  if (pin < 16 || pin > 31) {
    if (pin_ok(pin)) log::error("P%c%u has no ADC input (PB0..PB15 have)", letter(pin), unsigned(pin & 15u));
    return Err::Invalid;
  }
  if (!g_adc_on) {
    g_adc_lock.create();
    {
      NoIrq lock;
      CLK->CLKSEL2 = (CLK->CLKSEL2 & ~CLK_CLKSEL2_ADCSEL_Msk) | CLK_CLKSEL2_ADCSEL_HIRC;
      CLK->CLKDIV0 = (CLK->CLKDIV0 & ~CLK_CLKDIV0_ADCDIV_Msk) | (kClock / kAdcClock - 1u) << CLK_CLKDIV0_ADCDIV_Pos;
      CLK->APBCLK0 |= CLK_APBCLK0_ADCCKEN_Msk;
    }
    ADC->ADCR = ADC_ADCR_ADEN_Msk;
    delay_us(20);   // enable to ready
    ADC->ADCALSTSR = ADC_ADCALSTSR_CALIF_Msk;   // the chip forgets the calibration without power
    ADC->ADCALR |= ADC_ADCALR_CALEN_Msk;
    ADC->ADCR |= ADC_ADCR_ADST_Msk;
    if (!adc_wait(ADC->ADCALSTSR, ADC_ADCALSTSR_CALIF_Msk)) {
      log::error("the ADC does not end its calibration");
      return Err::Timeout;
    }
    g_adc_on = true;
  }
  pin_mode(pin, kIn);
  {
    NoIrq lock;
    port_of(pin)->DINOFF |= 0x10000u << (pin & 15u);   // the digital input is off, or it takes current at half the supply
  }
  pin_function(pin, 1);   // ADC0_CHn on every pin of port B
  *channel = uint8_t(pin - 16u);
  return Err::Ok;
}
}  // namespace

Err AnalogIn::begin() { return channel_ != 0xFF ? Err::Ok : adc_open(pin_, &channel_); }
std::optional<uint16_t> AnalogIn::read_raw() {
  if (channel_ == 0xFF || g_adc_stream) return std::nullopt;
  detail::BusGuard guard(g_adc_lock, 50);
  if (!guard.ok()) return std::nullopt;
  ADC->ESMPCTL = kAdcLonger;
  ADC->ADCHER = 1u << channel_;
  ADC->ADSR0 = ADC_ADSR0_ADF_Msk;
  ADC->ADCR = ADC_ADCR_ADEN_Msk | ADC_ADCR_ADST_Msk;
  if (!adc_wait(ADC->ADSR0, ADC_ADSR0_ADF_Msk)) return std::nullopt;
  return uint16_t(ADC->ADDR[channel_] & 0xFFFu);
}
// Against AVDD, 3.3 V assumed.
namespace {
uint16_t adc_mv(uint16_t raw) { return uint16_t((uint32_t(raw) * 3300u + 2047u) / 4095u); }
}  // namespace
std::optional<uint16_t> AnalogIn::read_mv() {
  const auto raw = read_raw();
  if (!raw) return std::nullopt;
  return adc_mv(*raw);
}

// A timer starts each conversion; PDMA channel 0 puts the result into the ring. Its only descriptor names itself as the next one, so it never ends.
namespace {
struct Descriptor {
  uint32_t ctl, src, dest, next;
};
struct {
  volatile uint16_t ring[VR_ANALOG_STREAM_SAMPLES];
  Descriptor again;
} g_stream;
constexpr uint32_t kStreamCtl = (VR_ANALOG_STREAM_SAMPLES - 1u) << PDMA_DSCT_CTL_TXCNT_Pos | PDMA_WIDTH_16 | PDMA_SAR_FIX | PDMA_DAR_INC | PDMA_REQ_SINGLE | PDMA_OP_SCATTER;

uint16_t stream_head() {   // where the next sample goes: the count of transfers left, less one, is in the descriptor in use
  const uint32_t left = PDMA->DSCT[0].CTL >> PDMA_DSCT_CTL_TXCNT_Pos;
  return uint16_t(left < VR_ANALOG_STREAM_SAMPLES ? VR_ANALOG_STREAM_SAMPLES - 1u - left : 0u);
}
}  // namespace

Err AnalogStream::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 1000000u) return Err::Invalid;
  if (g_adc_stream) return Err::Busy;
  uint8_t channel = 0xFF;
  if (Err e = adc_open(pin_, &channel); e != Err::Ok) return e;
  const uint8_t timer = timer_take();
  if (timer == 0xFF) {
    log::error("AnalogStream: no timer is free");
    return Err::Busy;
  }
  g_adc_stream = true;
  channel_ = channel;
  tail_ = 0;
  const uint32_t spare = kAdcClock / hz_ - kAdcClocks - 3u;   // the longest sampling time that fits, a few clocks left; 4 at 1 MHz
  ADC->ESMPCTL = spare < 255u ? spare : 255u;
  ADC->ADCHER = 1u << channel;
  {
    NoIrq lock;
    CLK->AHBCLK |= CLK_AHBCLK_PDMACKEN_Msk;
  }
  g_stream.again = {kStreamCtl, uint32_t(&ADC->ADPDMA), uint32_t(g_stream.ring), 0};
  PDMA->SCATBA = uint32_t(&g_stream.again) & 0xFFFF0000u;
  g_stream.again.next = uint32_t(&g_stream.again) & 0xFFFFu;
  PDMA->CHCTL |= 1u;
  PDMA->REQSEL0_3 = (PDMA->REQSEL0_3 & ~PDMA_REQSEL0_3_REQSRC0_Msk) | PDMA_ADC_RX << PDMA_REQSEL0_3_REQSRC0_Pos;
  PDMA->DSCT[0].SA = uint32_t(&ADC->ADPDMA);   // only NEXT counts here: the first request loads `again`
  PDMA->DSCT[0].DA = uint32_t(g_stream.ring);
  PDMA->DSCT[0].NEXT = g_stream.again.next;
  PDMA->DSCT[0].CTL = kStreamCtl;              // loads `again` at the first request; the count says "nothing yet" to stream_head()
  ADC->ADSR0 = ADC_ADSR0_ADF_Msk;
  ADC->ADCR = ADC_ADCR_ADEN_Msk | ADC_ADCR_PTEN_Msk | ADC_ADCR_TRGS_TIMER | ADC_ADCR_TRGEN_Msk;
  timer_setup(timer, hz_, TIMER_CTL_TRGADC_Msk);
  timer_of(timer)->CTL |= TIMER_CTL_CNTEN_Msk;
  return Err::Ok;
}
size_t AnalogStream::available() {
  if (channel_ == 0xFF) return 0;
  const int32_t n = int32_t(stream_head()) - int32_t(tail_);
  return size_t(n < 0 ? n + VR_ANALOG_STREAM_SAMPLES : n);
}
size_t AnalogStream::read(uint16_t* raw, size_t n) {
  if (channel_ == 0xFF) return 0;
  const uint16_t head = stream_head();
  size_t k = 0;
  for (; k < n && tail_ != head; ++k) {
    raw[k] = g_stream.ring[tail_] & 0xFFFu;
    tail_ = uint16_t(tail_ + 1u == VR_ANALOG_STREAM_SAMPLES ? 0 : tail_ + 1u);
  }
  return k;
}
uint16_t AnalogStream::to_mv(uint16_t raw) const { return adc_mv(raw); }

// ---- Pwm on PWM0 and PWM1: counters 0, 2 and 4 count up; high from 0 to the comparator. Changes act at the end of the period ----
namespace {
struct PwmCounter {
  uint32_t hz, top;       // clocks of a period; hz 0: free
  uint16_t permille[2];
  uint8_t pins[2];        // of channels 0 and 1 of the pair; 0xFF: free
};
PwmCounter g_pwm[6] = {{0, 0, {}, {0xFF, 0xFF}}, {0, 0, {}, {0xFF, 0xFF}}, {0, 0, {}, {0xFF, 0xFF}},
                       {0, 0, {}, {0xFF, 0xFF}}, {0, 0, {}, {0xFF, 0xFF}}, {0, 0, {}, {0xFF, 0xFF}}};
PWM_T* pwm_of(uint8_t counter) { return counter < 3 ? PWM0 : PWM1; }

bool pwm_clock(uint32_t hz, uint32_t* prescale, uint32_t* top) {
  if (hz == 0 || hz > kClock / 100u) return false;   // steps of 1 % at least
  const uint32_t clocks = (kClock + hz / 2u) / hz;
  *prescale = (clocks - 1u) >> 16;                   // 732 at 1 Hz, of 12 bits
  *top = clocks / (*prescale + 1u);
  return true;
}
void pwm_rate(uint8_t c, uint32_t hz, uint32_t prescale, uint32_t top) {
  g_pwm[c].hz = hz;
  g_pwm[c].top = top;
  pwm_of(c)->CLKPSC[c % 3u] = prescale;
  pwm_of(c)->PERIOD[c % 3u * 2u] = top - 1u;
}
void pwm_duty(uint8_t c, uint8_t side) {
  const PwmCounter& p = g_pwm[c];
  const uint32_t ch = c % 3u * 2u + side, high = (uint32_t(p.permille[side]) * p.top + 500u) / 1000u;
  PWM_T* u = pwm_of(c);
  u->CMPDAT[ch] = high;   // above PERIOD at full duty: it never goes low
  NoIrq lock;
  if (high == 0) u->MSKEN |= 1u << ch;   // held low (MSK is 0): with 0 in the comparator both events meet
  else u->MSKEN &= ~(1u << ch);
}
}  // namespace

Err Pwm::begin() {
  if (timer_ != 0xFF) return Err::Ok;
  uint32_t prescale, top;
  if (!pin_ok(pin_) || !pwm_clock(hz_, &prescale, &top)) return Err::Invalid;
  const PinRoute* route = nullptr;
  bool any = false;
  for (int fresh = 0; fresh < 2 && !route; ++fresh)   // first a counter that runs at this rate, then a free one
    for (const PinRoute& r : kPwmPins) {
      if (r.pin != pin_) continue;
      any = true;
      const PwmCounter& p = g_pwm[(r.signal >> 4) * 3u + (r.signal & 15u) / 2u];
      if (p.pins[r.signal & 1u] == 0xFF && p.hz == (fresh ? 0u : hz_)) {
        route = &r;
        break;
      }
    }
  if (!route) {
    if (any) log::error("P%c%u: its PWM counter is in use at another frequency, or its channel by another pin", letter(pin_), unsigned(pin_ & 15u));
    else log::error("P%c%u has no PWM output", letter(pin_), unsigned(pin_ & 15u));
    return any ? Err::Busy : Err::Invalid;
  }
  const uint8_t unit = route->signal >> 4, ch = route->signal & 15u, c = uint8_t(unit * 3u + ch / 2u);
  PWM_T* u = pwm_of(c);
  {
    NoIrq lock;
    CLK->CLKSEL2 |= CLK_CLKSEL2_PWM0SEL_Msk << unit;   // PCLK0, PCLK1: 48 MHz
    CLK->APBCLK1 |= CLK_APBCLK1_PWM0CKEN_Msk << unit;
  }
  timer_ = c;
  channel_ = ch & 1u;
  g_pwm[c].pins[channel_] = uint8_t(pin_);
  g_pwm[c].permille[channel_] = 0;
  const bool fresh = g_pwm[c].hz == 0;
  if (fresh) pwm_rate(c, hz_, prescale, top);
  pwm_duty(c, channel_);
  {
    NoIrq lock;
    u->WGCTL0 = (u->WGCTL0 & ~(0x30003u << ch * 2u)) | 2u << ch * 2u;   // at 0: high
    u->WGCTL1 = (u->WGCTL1 & ~(0x30003u << ch * 2u)) | 1u << ch * 2u;   // at the comparator, counting up: low
    u->POEN |= 1u << ch;
    if (fresh) u->CNTEN |= 1u << (ch & ~1u);
  }
  pin_function(pin_, route->mfp);
  return Err::Ok;
}
bool Pwm::set_duty_permille(uint16_t permille) {
  if (timer_ == 0xFF) return false;
  g_pwm[timer_].permille[channel_] = permille > 1000 ? 1000 : permille;
  pwm_duty(timer_, channel_);
  return true;
}
Err Pwm::set_hz(uint32_t hz) {
  uint32_t prescale, top;
  if (timer_ == 0xFF || !pwm_clock(hz, &prescale, &top)) return Err::Invalid;
  pwm_rate(timer_, hz, prescale, top);
  for (uint8_t side = 0; side < 2; ++side)
    if (g_pwm[timer_].pins[side] != 0xFF) pwm_duty(timer_, side);
  hz_ = hz;
  return Err::Ok;
}
}  // namespace verino

#include "soft_counter.h"   // vr::Counter and vr::Encoder on pin interrupts
namespace verino {
bool soft::level(PinId id) { return line_of(id) & 1u; }
Err soft::input(PinId id) {
  if (!pin_ok(id)) return Err::Invalid;
  pin_pullup(id);
  pin_function(id, 0);
  return Err::Ok;
}
void soft::on_edge(PinId id, void (*cb)(void*), void* ctx, uint8_t edge) { pin_attach(id, cb, ctx, edge); }

// ---- reset reasons, watchdog, sleep, flash ----
namespace {
constexpr uint32_t kMark = 0x51EE9000u;   // plus a sleep::Wake: deep() restarted the chip
[[gnu::section(".noinit")]] volatile uint32_t g_deep_mark;
uint32_t g_rststs = 0;
sleep::Wake g_wake = sleep::Wake::PowerOn;
bool g_from_sleep = false, g_ram_kept = false;

void unlock(volatile uint32_t& reg, uint32_t clear, uint32_t set) {   // one change of a protected register
  NoIrq lock;
  SYS_UnlockReg();
  reg = (reg & ~clear) | set;
  SYS_LockReg();
}
void lirc_start() {   // 38.4 kHz, runs in Power-down mode too
  unlock(CLK->PWRCTL, CLK_PWRCTL_PDWKIF_Msk, CLK_PWRCTL_LIRCEN_Msk);
  const uint32_t t0 = micros();
  while (!(CLK->STATUS & CLK_STATUS_LIRCSTB_Msk) && micros() - t0 < 5000u) {   // 0.5 ms
  }
}

constexpr uint32_t kLirc = 38400u;
uint8_t g_sleep_timer = 0xFF;
volatile bool g_sleep_over = false;
void sleep_isr(void*) {
  timer_of(g_sleep_timer)->INTSTS = TIMER_INTSTS_TIF_Msk | TIMER_INTSTS_TWKF_Msk;   // both, or the chip does not enter Power-down again
  g_sleep_over = true;
}
void sleep_timer_stop() {
  TIMER_T* t = timer_of(g_sleep_timer);
  t->CTL = TIMER_CTL_RSTCNT_Msk;
  const uint32_t t0 = micros();
  while ((t->CTL & (TIMER_CTL_RSTCNT_Msk | TIMER_CTL_ACTSTS_Msk)) && micros() - t0 < 500u) {   // some clocks of 26 us
  }
}
void sleep_timer_start(uint32_t ticks) {
  TIMER_T* t = timer_of(g_sleep_timer);
  sleep_timer_stop();
  g_sleep_over = false;
  t->INTSTS = TIMER_INTSTS_TIF_Msk | TIMER_INTSTS_TWKF_Msk;
  t->CMP = ticks;
  t->CTL = TIMER_CTL_INTEN_Msk | TIMER_CTL_WKEN_Msk | TIMER_PERIODIC_MODE;
  t->CTL |= TIMER_CTL_CNTEN_Msk;
}
// The oscillator's rate from the 48 MHz one: it is off by up to 15 % over temperature and supply.
uint32_t lirc_hz() {
  static uint32_t hz = 0, at = 0;
  if (hz && millis() - at < 60000u) return hz;
  TIMER_T* t = timer_of(g_sleep_timer);
  sleep_timer_start(0xFFFFFFu);
  const uint32_t begin = micros();
  uint32_t t0 = begin, t1, c0 = 0, c1;
  while ((c0 = t->CNT & TIMER_CNT_CNT_Msk) < 1u && (t0 = micros()) - begin < 1000u) {
  }
  t0 = micros();
  do {
    c1 = t->CNT & TIMER_CNT_CNT_Msk;
    t1 = micros();
  } while (c1 - c0 < 128u && t1 - t0 < 6000u);
  sleep_timer_stop();
  const uint32_t us = t1 - t0, found = us ? ((c1 - c0) * 1000000u + us / 2u) / us : 0;
  hz = found > kLirc * 8u / 10u && found < kLirc * 12u / 10u ? found : kLirc;
  at = millis();
  return hz;
}

// Power-down mode until the time is over or the pin is at its level. SysTick stands still in it; the time is taken from the timer.
// Other interrupts that wake the chip run and the sleep goes on after them.
Err idle(uint32_t ms, PinId pin, bool wake_level, sleep::Wake* why) {
  if (g_sleep_timer == 0xFF) {
    const uint8_t i = timer_take();
    if (i == 0xFF) {
      log::error("sleep: no timer is free");
      return Err::Busy;
    }
    lirc_start();
    {
      NoIrq lock;
      CLK->APBCLK0 |= CLK_APBCLK0_TMR0CKEN_Msk << i;
      CLK->CLKSEL1 = (CLK->CLKSEL1 & ~(CLK_CLKSEL1_TMR0SEL_Msk << i * 4u)) | 5u << (CLK_CLKSEL1_TMR0SEL_Pos + i * 4u);   // 5: LIRC
    }
    g_timer[i] = {sleep_isr, nullptr};
    g_sleep_timer = i;
    const IRQn_Type irq = IRQn_Type(TMR0_IRQn + i);
    NVIC_SetPriority(irq, 1);
    NVIC_EnableIRQ(irq);
  }
  TIMER_T* t = timer_of(g_sleep_timer);
  const uint32_t hz = lirc_hz();
  for (uint8_t p = 0; p < VR_NUMICRO_UARTS; ++p) {   // what is being sent goes out first
    const uint32_t t0 = micros();
    while (g_uart_open[p] && !(uart_of(p)->FIFOSTS & UART_FIFOSTS_TXEMPTYF_Msk) && micros() - t0 < 20u * g_uart_byte_us[p]) {
    }
  }

  uint32_t inten = 0, inttype = 0;
  const uint32_t bit = pin != kNoPin ? 1u << (pin & 15u) : 0;
  GPIO_T* g = pin != kNoPin ? port_of(pin) : nullptr;
  if (g) {
    const IRQn_Type irq = (pin >> 4) >= 2 && (pin >> 4) <= 5 ? GPIO_PCPDPEPF_IRQn : GPIO_PAPBPGPH_IRQn;
    {
      NoIrq lock;
      inten = g->INTEN & (bit | bit << 16);
      inttype = g->INTTYPE & bit;
      g_wake_pin.woke = false;
      g_wake_pin.quiet = !(inten & (wake_level ? bit << 16 : bit));
      g_wake_pin.id = uint8_t(pin);
      g->INTEN &= ~(bit | bit << 16);
      g->INTTYPE |= bit;   // a level
      g->INTSRC = bit;
      g->INTEN |= wake_level ? bit << 16 : bit;
    }
    NVIC_SetPriority(irq, 2);
    NVIC_EnableIRQ(irq);
  }

  const uint32_t t0 = micros();
  const uint64_t want = ms ? (uint64_t(ms) * hz + 999u) / 1000u : ~uint64_t(0);
  uint64_t slept = 0;
  bool by_pin = false;
  while (slept < want && !by_pin) {
    uint32_t part = want - slept > 0xFFFFFFu ? 0xFFFFFFu : uint32_t(want - slept);   // 437 s
    if (part < 4u) part = 4u;
    sleep_timer_start(part);
    for (;;) {
      __disable_irq();   // an interrupt between the check and WFI still ends the WFI
      by_pin = g && (g_wake_pin.woke || (line_of(pin) & 1u) == uint32_t(wake_level));
      if (g_sleep_over || by_pin) {
        __enable_irq();
        break;
      }
      SYS_UnlockReg();
      SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
      CLK->PWRCTL |= CLK_PWRCTL_PDWKIF_Msk | CLK_PWRCTL_PDEN_Msk;
      __DSB();
      __WFI();
      SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;   // delay_ms() waits with a plain WFI
      CLK->PWRCTL &= ~CLK_PWRCTL_PDEN_Msk;
      SYS_LockReg();
      __enable_irq();
      __ISB();
    }
    uint32_t count = t->CNT & TIMER_CNT_CNT_Msk;
    if (g_sleep_over) count = part + (t->CNT & TIMER_CNT_CNT_Msk);   // it has begun again
    slept += count;
  }
  sleep_timer_stop();
  if (g) {
    NoIrq lock;
    g_wake_pin.id = 0xFF;
    g->INTEN &= ~(bit | bit << 16);
    g->INTTYPE = (g->INTTYPE & ~bit) | inttype;
    g->INTSRC = bit;
    g->INTEN |= inten;
  }

  static uint32_t rest = 0;   // microseconds below one millisecond
  uint32_t k;
  {
    NoIrq lock;
    const uint32_t awake = micros() - t0;   // SysTick has counted that already
    const uint64_t all = slept * 1000000u / hz;
    const uint64_t add = (all > awake ? all - awake : 0u) + rest;
    k = uint32_t(add / 1000u);
    rest = uint32_t(add % 1000u);
    g_ms = g_ms + k;
    g_st.ms += k;
  }
#if VR_RTOS_KERNEL
  if (detail::rtos_running()) xTaskCatchUpTicks(TickType_t(k));   // every task slept: waits that ran out end now
#endif
  *why = by_pin ? sleep::Wake::Pin : sleep::Wake::Timer;
  return Err::Ok;
}
}  // namespace

namespace sleep {
Wake reason() { return g_wake; }

Err light(uint32_t ms, PinId wake_pin, bool wake_level) {
  if ((ms == kNoTimer && wake_pin == kNoPin) || (wake_pin != kNoPin && !pin_ok(wake_pin))) return Err::Invalid;
  return idle(ms, wake_pin, wake_level, &g_wake);
}
Err deep(uint32_t ms, PinId wake_pin, bool wake_level) {
  if ((ms == kNoTimer && wake_pin == kNoPin) || (wake_pin != kNoPin && !pin_ok(wake_pin))) return Err::Invalid;
  if (wake_pin != kNoPin) {
    if (wake_level) pin_mode(wake_pin, kIn);
    else pin_pullup(wake_pin);   // holds the idle level meanwhile
    pin_function(wake_pin, 0);
  }
  Wake why = Wake::Other;
  if (const Err e = idle(ms, wake_pin, wake_level, &why); e != Err::Ok) return e;
  g_deep_mark = kMark + uint32_t(why);
  __DSB();
  NVIC_SystemReset();
}
}  // namespace sleep

Reset reset_reason() {
  if (g_from_sleep) return Reset::Sleep;
  if (g_rststs & SYS_RSTSTS_PORF_Msk) return Reset::PowerOn;   // it sets others with it
  if (g_rststs & SYS_RSTSTS_WDTRF_Msk) return Reset::Watchdog;
  if (g_rststs & SYS_RSTSTS_CPULKRF_Msk) return Reset::Panic;
  if (g_rststs & (SYS_RSTSTS_BODRF_Msk | SYS_RSTSTS_LVRF_Msk)) return Reset::Brownout;
  if (g_rststs & (SYS_RSTSTS_SYSRF_Msk | SYS_RSTSTS_CPURF_Msk)) return Reset::Software;
  if (g_rststs & SYS_RSTSTS_PINRF_Msk) return Reset::Pin;
  return Reset::Other;
}
void restart() { NVIC_SystemReset(); }

namespace watchdog {
Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0) return Err::Invalid;
  uint32_t step = 0;   // 2^(4 + 2 * step) clocks, less 15 %, at least the time asked for
  while (step < 9u && (16u << 2u * step) * 85u / (kLirc / 10u) < timeout_ms) ++step;
  if (step > 8u) return Err::Invalid;
  lirc_start();
  unlock(CLK->APBCLK0, 0, CLK_APBCLK0_WDTCKEN_Msk);
  unlock(CLK->CLKSEL1, 0, CLK_CLKSEL1_WDTSEL_Msk);   // 3: LIRC
  const uint32_t t0 = micros();
  while ((WDT->CTL & WDT_CTL_SYNC_Msk) && micros() - t0 < 1000u) {   // an earlier begin() is still on its way to the 38.4 kHz side
  }
  unlock(WDT->CTL, 0xFFFFFFFFu, step << WDT_CTL_TOUTSEL_Pos | WDT_CTL_WDTEN_Msk | WDT_CTL_RSTEN_Msk);
  feed();
  return Err::Ok;
}
void feed() { WDT->RSTCNT = WDT_RESET_COUNTER_KEYWORD; }
}  // namespace watchdog

// Runs from RAM with interrupts off: the flash cannot be read while it is written or erased (60 us a word, 20 ms a page), and the CPU would stand
// still for it. It counts the ticks that SysTick gives meanwhile.
[[gnu::section(".ramfunc"), gnu::noinline, gnu::long_call]] static uint32_t flash_wait() {
  uint32_t ticks = 0;
  FMC->ISPTRG = FMC_ISPTRG_ISPGO_Msk;
  while (FMC->ISPTRG & FMC_ISPTRG_ISPGO_Msk)
    if (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) ++ticks;
  return ticks;
}
namespace detail {
bool numicro_flash(bool program, uint32_t at, uint32_t w);   // stm32_settings.ipp
}
bool detail::numicro_flash(bool program, uint32_t at, uint32_t w) {
  uint32_t lost;
  bool ok;
  {
    NoIrq lock;
    systick_catch_up();
    [[maybe_unused]] const uint32_t seen = SysTick->CTRL;   // clears COUNTFLAG
    const uint32_t before = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) ? 1u : 0u;
    SYS_UnlockReg();
    CLK->AHBCLK |= CLK_AHBCLK_ISPCKEN_Msk;
    FMC->ISPCTL |= FMC_ISPCTL_ISPFF_Msk | FMC_ISPCTL_ISPEN_Msk | FMC_ISPCTL_APUEN_Msk;   // ISPFF: written 1 to clear
    FMC->ISPCMD = program ? FMC_ISPCMD_PROGRAM : FMC_ISPCMD_PAGE_ERASE;
    FMC->ISPADDR = at;
    FMC->ISPDAT = w;
    lost = before + flash_wait() + (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk ? 1u : 0u);
    ok = !(FMC->ISPCTL & FMC_ISPCTL_ISPFF_Msk);
    FMC->ISPCTL &= ~(FMC_ISPCTL_ISPEN_Msk | FMC_ISPCTL_APUEN_Msk);
    SYS_LockReg();
    const uint32_t after = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) ? 1u : 0u;
    lost -= lost ? after : 0u;   // its interrupt still counts that one
    g_ms = g_ms + lost;
    g_st = {g_ms, SysTick->VAL, after};
  }
#if VR_RTOS_KERNEL
  if (lost && rtos_running()) xTaskCatchUpTicks(TickType_t(lost));
#endif
  return ok;
}

// Before the constructors run: why the chip started, and whether RAM still holds what it did.
void boot_reason() {
  g_rststs = SYS->RSTSTS;
  SYS->RSTSTS = g_rststs;   // the bits add up until written 1
  const uint32_t mark = g_deep_mark - kMark;
  g_ram_kept = !(g_rststs & (SYS_RSTSTS_PORF_Msk | SYS_RSTSTS_LVRF_Msk | SYS_RSTSTS_BODRF_Msk));
  g_deep_mark = 0;
  if (g_ram_kept && (g_rststs & SYS_RSTSTS_SYSRF_Msk) && (mark == uint32_t(sleep::Wake::Timer) || mark == uint32_t(sleep::Wake::Pin))) {
    g_wake = sleep::Wake(mark);
    g_from_sleep = true;
  }
}

// ---- log console, start ----
namespace {
void vlog(const char* tag, const char* fmt, va_list ap) {
  char buf[128];
  size_t n = format(buf, sizeof buf, "[%s] ", tag);
  n += vformat(buf + n, sizeof buf - n - 2, fmt, ap);
  if (n > sizeof buf - 3) n = sizeof buf - 3;
  buf[n++] = '\r';
  buf[n++] = '\n';
  detail::BusGuard guard(g_log_lock, 100);
  if (guard.ok()) uart_tx(VR_LOG_UART_PORT, reinterpret_cast<const uint8_t*>(buf), n);
}
}  // namespace
#if VR_RTOS
void detail::rtos_locks_create() { g_log_lock.create(); g_adc_lock.create(); }
#endif
namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void warn(const char* f, ...) { va_list ap; va_start(ap, f); vlog("W", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); for (;;) {} }
}  // namespace log

namespace detail {
void log_raw(const char* s, size_t n) { uart_tx(VR_LOG_UART_PORT, reinterpret_cast<const uint8_t*>(s), n); }

void system_init() {
  SYS_UnlockReg();
  CLK->PWRCTL |= CLK_PWRCTL_HIRCEN_Msk;
  for (uint32_t n = 0; n < 100000u && !(CLK->STATUS & CLK_STATUS_HIRCSTB_Msk); ++n) {
  }
  CLK->CLKSEL0 = (CLK->CLKSEL0 & ~CLK_CLKSEL0_HCLKSEL_Msk) | CLK_CLKSEL0_HCLKSEL_HIRC;   // CONFIG0 may start the chip on the crystal
  CLK->CLKDIV0 &= ~CLK_CLKDIV0_HCLKDIV_Msk;
  SYS_LockReg();
  SysTick->LOAD = kReload;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
  uart_open(VR_LOG_UART_PORT, VR_LOG_TX_PIN, kNoPin, 115200);
}

namespace {
WallClock g_wall;
}  // namespace
void set_wall_clock_ms(int64_t unix_ms) {
  NoIrq lock;
  g_wall.set(unix_ms, millis());
}
int64_t wall_clock_ms() {
  NoIrq lock;
  return g_wall.read(millis());
}
uint32_t device_id(int word) {   // for vr::net's MAC address: words 0 and 1 of the chip's unique ID, through the flash controller
  NoIrq lock;
  SYS_UnlockReg();
  CLK->AHBCLK |= CLK_AHBCLK_ISPCKEN_Msk;
  FMC->ISPCTL |= FMC_ISPCTL_ISPEN_Msk;
  FMC->ISPCMD = FMC_ISPCMD_READ_UID;
  FMC->ISPADDR = uint32_t(word & 1) << 2;
  FMC->ISPDAT = 0;
  FMC->ISPTRG = FMC_ISPTRG_ISPGO_Msk;
  __ISB();
  while (FMC->ISPTRG & FMC_ISPTRG_ISPGO_Msk) {
  }
  const uint32_t id = FMC->ISPDAT;
  FMC->ISPCTL &= ~FMC_ISPCTL_ISPEN_Msk;
  SYS_LockReg();
  return id;
}
}  // namespace detail
}  // namespace verino

// The startup file ends in __START (= vr_start, set by tools/verino_pre.py): run the C++ constructors (the AutoBegin lists), then main().
extern "C" int main();
extern "C" void __libc_init_array(void);
extern "C" uint32_t __noinit_start, __noinit_end;
extern "C" void vr_start() {
  verino::boot_reason();
  if (!verino::g_ram_kept)
    for (volatile uint32_t* p = &__noinit_start; p < &__noinit_end; ++p) *p = 0;
  __libc_init_array();
  main();
  for (;;) {}
}
extern "C" void SysTick_Handler() {
  verino::g_ms = verino::g_ms + 1;
#if VR_RTOS_KERNEL
  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) xPortSysTickHandler();
#endif
}
extern "C" void GPABGH_IRQHandler() { verino::gpio_isr(0xC3); }
extern "C" void GPCDEF_IRQHandler() { verino::gpio_isr(0x3C); }
extern "C" void TMR0_IRQHandler() { verino::timer_isr(0); }
extern "C" void TMR1_IRQHandler() { verino::timer_isr(1); }
extern "C" void TMR2_IRQHandler() { verino::timer_isr(2); }
extern "C" void TMR3_IRQHandler() { verino::timer_isr(3); }
namespace {
void uart_pair(uint8_t a, uint8_t b) {
  if (!verino::g_uart_isr) return;
  verino::g_uart_isr(a);
  verino::g_uart_isr(b);
}
}  // namespace
extern "C" void UART02_IRQHandler() { uart_pair(0, 2); }
extern "C" void UART13_IRQHandler() { uart_pair(1, 3); }
extern "C" void UART46_IRQHandler() { uart_pair(4, 6); }
extern "C" void UART57_IRQHandler() { uart_pair(5, 7); }

extern "C" int _gettimeofday(struct timeval* tv, void*) {
  if (tv) {
    const int64_t ms = verino::detail::wall_clock_ms();
    tv->tv_sec = time_t(ms / 1000);
    tv->tv_usec = suseconds_t((ms % 1000) * 1000);
  }
  return 0;
}
#endif
