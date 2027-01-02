// Microchip SAM D21G backend (change note 0044, Cortex-M0+), straight on the registers of chipdata/microchip/samd21/include.
// Facts from those headers and the SAM D21 data sheet (Atmel-42181G, "DS" below); checked in Simora (Renode) only, NOT on a board. Apache-2.0.
//
// PinId = port * 32 + pin: PA17 is 17, PB22 is 54. The bus number of a Uart, an I2c and a Spi is its SERCOM, 0 to 5; a SERCOM has one use.
//   Clock: DFLL48M for the core and every unit, with the factory's calibration at first. The 32.768 kHz crystal needs up to a second to start;
//   when it runs, the DFLL follows it. Without a crystal it stays as it was calibrated.
//   SysTick: millis() and micros().   TC3..5: vr::Timer.   EIC: 16 interrupt lines, each shared by some pins (PA2, PA18 and PB2 have line 2): one at a time.
//   AnalogIn, AnalogStream on the ADC against the supply, 3.3 V assumed; the stream takes a timer, an event channel and DMA channel 0. AnalogOut: PA2.
//   Pwm on TCC0..2: a frequency for each, so three. Counter and Encoder count pin interrupts (soft_counter.h).
//   vr::Settings in the last 16 KB of the flash; vr::watchdog; vr::sleep is STANDBY with the RTC on the crystal.
//   The first 8 KB of the flash belong to the board's bootloader.
// Build flags: VR_LOG_UART_PORT, VR_LOG_TX_PIN (console), from chipdata/families.json.
#if defined(VR_BACKEND_SAMD21)
#include "verino.h"
#include "samd21g18a.h"
#include "verino_sleep.h"
#include "verino_watchdog.h"
#include "clock64.h"
#include "i2c_free.h"
#include "rtos_lock.h"
#include "wall_clock.h"
#include "samd21_pins.h"

#include <stdarg.h>
#include <string.h>
#include <sys/time.h>

#ifndef VR_LOG_UART_PORT
#define VR_LOG_UART_PORT 5
#endif
#ifndef VR_LOG_TX_PIN
#define VR_LOG_TX_PIN 54   // PB22
#endif
#ifndef VR_ANALOG_STREAM_SAMPLES
#define VR_ANALOG_STREAM_SAMPLES 256
#endif
static_assert(VR_ANALOG_STREAM_SAMPLES >= 16 && VR_ANALOG_STREAM_SAMPLES <= 4096, "VR_ANALOG_STREAM_SAMPLES: 16 .. 4096");
#ifndef VR_UART_RX_BUFFER
#define VR_UART_RX_BUFFER 256
#endif
static_assert(VR_UART_RX_BUFFER >= 16 && VR_UART_RX_BUFFER <= 4096, "VR_UART_RX_BUFFER: 16 .. 4096 bytes");
constexpr uint8_t kSercoms = 6;
static_assert(VR_LOG_UART_PORT < kSercoms, "VR_LOG_UART_PORT: 0 .. 5");

#if VR_RTOS_KERNEL
extern "C" void xPortSysTickHandler(void);
#endif
namespace verino {
namespace {
detail::BusLock g_log_lock;   // empty without FreeRTOS
void crystal_look();
}  // namespace
}  // namespace verino
#define VR_EVERY_MS() verino::crystal_look()
#include "systick48.h"
namespace verino {

// ---- clocks: generator 0 the core and the units, 1 the crystal, 3 the 32 kHz RC oscillator, 4 a slow one for I2C below 93 kHz ----
namespace {
void gclk_wait() {
  while (GCLK_REGS->GCLK_STATUS & GCLK_STATUS_SYNCBUSY_Msk) {
  }
}
void gclk_make(uint8_t gen, uint32_t flags, uint32_t div = 1) {
  GCLK_REGS->GCLK_GENDIV = GCLK_GENDIV_ID(gen) | GCLK_GENDIV_DIV(div);
  gclk_wait();
  GCLK_REGS->GCLK_GENCTRL = GCLK_GENCTRL_ID(gen) | GCLK_GENCTRL_GENEN_Msk | flags;
  gclk_wait();
}
void gclk_give(uint8_t unit, uint8_t gen = 0) {
  GCLK_REGS->GCLK_CLKCTRL = uint16_t(GCLK_CLKCTRL_ID(unit) | GCLK_CLKCTRL_GEN(gen) | GCLK_CLKCTRL_CLKEN_Msk);
  gclk_wait();
}
void dfll_wait() {
  while (!(SYSCTRL_REGS->SYSCTRL_PCLKSR & SYSCTRL_PCLKSR_DFLLRDY_Msk)) {
  }
}
volatile bool g_crystal_wait = false, g_crystal = false;

void crystal_look() {   // in SysTick: once the crystal swings, the DFLL follows it, without a jump of the clock
  if (!g_crystal_wait) return;
  if (!(SYSCTRL_REGS->SYSCTRL_PCLKSR & SYSCTRL_PCLKSR_XOSC32KRDY_Msk)) {
    if (g_ms > 5000u) g_crystal_wait = false;   // no crystal
    return;
  }
  g_crystal_wait = false;
  gclk_make(1, GCLK_GENCTRL_SRC_XOSC32K | GCLK_GENCTRL_RUNSTDBY_Msk);
  gclk_give(GCLK_CLKCTRL_ID_DFLL48_Val, 1);
  const uint32_t coarse = (SYSCTRL_REGS->SYSCTRL_DFLLVAL & SYSCTRL_DFLLVAL_COARSE_Msk) >> SYSCTRL_DFLLVAL_COARSE_Pos;
  dfll_wait();
  SYSCTRL_REGS->SYSCTRL_DFLLMUL = SYSCTRL_DFLLMUL_CSTEP(coarse / 4u + 1u) | SYSCTRL_DFLLMUL_FSTEP(10) | SYSCTRL_DFLLMUL_MUL(1465);   // 48.005 MHz
  dfll_wait();
  SYSCTRL_REGS->SYSCTRL_DFLLCTRL = uint16_t(SYSCTRL_DFLLCTRL_ENABLE_Msk | SYSCTRL_DFLLCTRL_MODE_Msk);
  dfll_wait();
  g_crystal = true;
}
}  // namespace

// ---- pins ----
namespace {
constexpr bool pin_ok(PinId id) { return id < 64; }   // PA0..PB31
constexpr uint32_t bit_of(PinId id) { return 1u << (id & 31u); }
port_group_registers_t& port_of(PinId id) { return PORT_REGS->GROUP[id >> 5]; }
char letter(PinId id) { return char('A' + (id >> 5)); }
bool level_of(PinId id) { return port_of(id).PORT_IN & bit_of(id); }

constexpr uint8_t kGpio = 0xFF;
void pin_function(PinId id, uint8_t mux, uint8_t config = 0) {   // mux: 0 (A) .. 7 (H), or kGpio
  NoIrq lock;
  port_group_registers_t& g = port_of(id);
  const uint8_t n = id & 31u;
  if (mux != kGpio) {
    const uint8_t at = (n & 1u) * 4u;
    g.PORT_PMUX[n >> 1] = uint8_t((g.PORT_PMUX[n >> 1] & ~(15u << at)) | mux << at);
    config |= PORT_PINCFG_PMUXEN_Msk;
  }
  g.PORT_PINCFG[n] = config;
}
void pin_input(PinId id, bool pull, bool up) {
  port_group_registers_t& g = port_of(id);
  g.PORT_DIRCLR = bit_of(id);
  if (up) g.PORT_OUTSET = bit_of(id);   // the direction of the pull
  else g.PORT_OUTCLR = bit_of(id);
  pin_function(id, kGpio, uint8_t(PORT_PINCFG_INEN_Msk | (pull ? PORT_PINCFG_PULLEN_Msk : 0)));
}
void pin_output(PinId id, bool high) {
  port_group_registers_t& g = port_of(id);
  if (high) g.PORT_OUTSET = bit_of(id);
  else g.PORT_OUTCLR = bit_of(id);
  g.PORT_DIRSET = bit_of(id);
  pin_function(id, kGpio, PORT_PINCFG_INEN_Msk);
}
bool is_output(PinId id) { return (port_of(id).PORT_DIR & bit_of(id)) && !(port_of(id).PORT_PINCFG[id & 31u] & PORT_PINCFG_PMUXEN_Msk); }

// The table's line for this pin whose signal's high half is `unit` (any: 0xFF).
template <size_t N>
const PinRoute* route_of(const PinRoute (&table)[N], PinId pin, uint8_t unit = 0xFF) {
  for (const PinRoute& r : table)
    if (r.pin == pin && (unit == 0xFF || r.signal >> 4 == unit)) return &r;
  return nullptr;
}
}  // namespace

// The chip has no open-drain outputs: such a pin is an output for low and an input for high.
Err Pin::begin() {
  if (!pin_ok(id_)) return Err::Invalid;
  switch (mode_) {
    case Output: pin_output(id_, is_output(id_) && (port_of(id_).PORT_OUT & bit_of(id_))); break;
    case Input: case OpenDrain: pin_input(id_, false, false); break;
    case InputPullup: pin_input(id_, true, true); break;
    case InputPulldown: pin_input(id_, true, false); break;
  }
  return Err::Ok;
}
void Pin::high() {
  if (mode_ == OpenDrain) port_of(id_).PORT_DIRCLR = bit_of(id_);
  else port_of(id_).PORT_OUTSET = bit_of(id_);
}
void Pin::low() {
  port_of(id_).PORT_OUTCLR = bit_of(id_);
  if (mode_ == OpenDrain) port_of(id_).PORT_DIRSET = bit_of(id_);
}
void Pin::toggle() {
  if (mode_ == OpenDrain) port_of(id_).PORT_DIRTGL = bit_of(id_);
  else port_of(id_).PORT_OUTTGL = bit_of(id_);
}
bool Pin::read() const { return level_of(id_); }

// ---- pin interrupts on the EIC ----
namespace {
struct Line {
  Pin::Callback cb;
  void* ctx;
  uint8_t pin;
  uint8_t sense;
};
Line g_line[16];
struct {
  uint8_t line = 0xFF;                // ends a sleep, by its level
  bool woke = false;
} volatile g_wake_line;
enum Sense : uint8_t { kOff = 0, kRise = 1, kFall = 2, kBoth = 3, kHigh = 4, kLow = 5 };

void eic_enable(bool on) {
  EIC_REGS->EIC_CTRL = on ? EIC_CTRL_ENABLE_Msk : 0;
  while (EIC_REGS->EIC_STATUS & EIC_STATUS_SYNCBUSY_Msk) {
  }
}
void line_sense(uint8_t line, uint8_t sense) {   // interrupts off; CONFIG can be written only while the unit is off
  static bool clocked = false;
  if (!clocked) {
    gclk_give(EIC_GCLK_ID);
    clocked = true;
  }
  eic_enable(false);
  const uint8_t at = (line & 7u) * 4u;
  EIC_REGS->EIC_CONFIG[line >> 3] = (EIC_REGS->EIC_CONFIG[line >> 3] & ~(15u << at)) | uint32_t(sense) << at;
  EIC_REGS->EIC_INTFLAG = 1u << line;
  eic_enable(true);
  if (sense) EIC_REGS->EIC_INTENSET = 1u << line;
  else EIC_REGS->EIC_INTENCLR = 1u << line;
}
uint8_t line_of(PinId pin) {   // 0xFF, with a log line: PA8 has the non-maskable interrupt only
  if (const PinRoute* r = pin_ok(pin) ? route_of(kEicPins, pin) : nullptr) return r->signal;
  log::error("P%c%u has no interrupt line", letter(pin), unsigned(pin & 31u));
  return 0xFF;
}
void eic_on() {
  NVIC_SetPriority(EIC_IRQn, 2);
  NVIC_EnableIRQ(EIC_IRQn);
}
void pin_to_eic(PinId pin) { pin_function(pin, 0, uint8_t(port_of(pin).PORT_PINCFG[pin & 31u] & (PORT_PINCFG_INEN_Msk | PORT_PINCFG_PULLEN_Msk))); }   // keeps its pull

void pin_attach(PinId id, Pin::Callback cb, void* ctx, uint8_t edge) {   // edge: 0 falling, 1 rising, 2 both
  const uint8_t line = line_of(id);
  if (line == 0xFF) return;
  Line& l = g_line[line];
  if (l.cb && l.pin != id) {
    if (cb) log::error("P%c%u: P%c%u has its interrupt line %u already", letter(id), unsigned(id & 31u), letter(l.pin), unsigned(l.pin & 31u), unsigned(line));
    return;
  }
  static constexpr Sense kSense[3] = {kFall, kRise, kBoth};
  {
    NoIrq lock;
    l = {cb, ctx, uint8_t(id), uint8_t(cb ? kSense[edge] : kOff)};
    if (cb) pin_to_eic(id);
    line_sense(line, l.sense);
  }
  eic_on();
}
}  // namespace
void Pin::attach(Callback cb, void* ctx, uint8_t edge) { pin_attach(id_, cb, ctx, edge); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }

// ---- vr::Timer on TC3..5, 16 bit, starting again at CC0 ----
namespace {
struct TimerSlot {
  Timer::Callback cb;
  void* ctx;
};
constexpr uint8_t kTimers = 3;
TimerSlot g_timer[kTimers];
uint8_t g_timers_taken = 0;   // bit n: TC3 + n
uint8_t timer_take() {        // the lowest free one, 0xFF when there is none
  for (uint8_t i = 0; i < kTimers; ++i)
    if (!(g_timers_taken >> i & 1u)) {
      g_timers_taken = uint8_t(g_timers_taken | 1u << i);
      return i;
    }
  return 0xFF;
}
tc_count16_registers_t& timer_of(uint8_t i) { return reinterpret_cast<tc_registers_t*>(0x42002C00u + i * 0x400u)->COUNT16; }
void timer_wait(tc_count16_registers_t& t) {
  while (t.TC_STATUS & TC_STATUS_SYNCBUSY_Msk) {
  }
}
// 48 MHz through the smallest divider that leaves at most `most` steps: 1, 2, 4, 8, 16, 64, 256, 1024 (TC and TCC alike). False: too slow.
bool divide(uint32_t clocks, uint32_t most, uint32_t* presc, uint32_t* steps) {
  static constexpr uint8_t kShift[8] = {0, 1, 2, 3, 4, 6, 8, 10};
  for (uint32_t i = 0; i < 8; ++i)
    if ((clocks >> kShift[i]) <= most) {
      *presc = i;
      *steps = clocks >> kShift[i];
      return true;
    }
  return false;
}
bool timer_setup(uint8_t i, uint32_t hz) {   // not started; 1 Hz is 46875 steps
  uint32_t presc, steps;
  if (!divide((kClock + hz / 2u) / hz, 65536u, &presc, &steps)) return false;
  {
    NoIrq lock;
    PM_REGS->PM_APBCMASK |= PM_APBCMASK_TC3_Msk << i;
  }
  gclk_give(i == 0 ? GCLK_CLKCTRL_ID_TCC2_TC3_Val : GCLK_CLKCTRL_ID_TC4_TC5_Val);
  tc_count16_registers_t& t = timer_of(i);
  t.TC_CTRLA = TC_CTRLA_SWRST_Msk;
  while (t.TC_CTRLA & TC_CTRLA_SWRST_Msk) {
  }
  timer_wait(t);
  t.TC_CTRLA = uint16_t(TC_CTRLA_MODE_COUNT16 | TC_CTRLA_WAVEGEN_MFRQ | TC_CTRLA_PRESCALER(presc) | TC_CTRLA_PRESCSYNC_PRESC);
  t.TC_CC[0] = uint16_t(steps - 1u);
  timer_wait(t);
  return true;
}
void timer_run(uint8_t i, bool on) {
  tc_count16_registers_t& t = timer_of(i);
  timer_wait(t);
  if (on) t.TC_CTRLA |= TC_CTRLA_ENABLE_Msk;
  else t.TC_CTRLA &= uint16_t(~TC_CTRLA_ENABLE_Msk);
  timer_wait(t);
}
void timer_isr(uint8_t i) {
  timer_of(i).TC_INTFLAG = TC_INTFLAG_OVF_Msk;
  if (g_timer[i].cb) g_timer[i].cb(g_timer[i].ctx);
}
}  // namespace

Err Timer::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 100000u) return Err::Invalid;
  const uint8_t i = timer_take();
  if (i == 0xFF) return Err::Busy;
  g_timer[i] = {cb_, ctx_};
  timer_setup(i, hz_);
  timer_of(i).TC_INTENSET = TC_INTENSET_OVF_Msk;
  unit_ = i;
  const IRQn_Type irq = IRQn_Type(TC3_IRQn + i);
  NVIC_SetPriority(irq, 1);
  NVIC_EnableIRQ(irq);
  timer_run(i, true);
  return Err::Ok;
}
void Timer::stop() {
  if (unit_ != 0xFF) timer_run(unit_, false);
}
void Timer::start() {
  if (unit_ == 0xFF) return;
  timer_run(unit_, false);
  timer_of(unit_).TC_COUNT = 0;   // a full period
  timer_of(unit_).TC_INTFLAG = TC_INTFLAG_OVF_Msk;
  timer_run(unit_, true);
}

// ---- the SERCOMs ----
namespace {
enum class Use : uint8_t { None, Uart, I2c, Spi };
Use g_use[kSercoms];
sercom_registers_t* sercom(uint8_t n) { return reinterpret_cast<sercom_registers_t*>(0x42000800u + n * 0x400u); }

Err sercom_take(uint8_t n, Use use) {   // with its clocks, and out of reset
  if (n >= kSercoms) return Err::Invalid;
  if (g_use[n] != Use::None && g_use[n] != use) {
    log::error("SERCOM%u is in use as another bus", unsigned(n));
    return Err::Busy;
  }
  g_use[n] = use;
  {
    NoIrq lock;
    PM_REGS->PM_APBCMASK |= PM_APBCMASK_SERCOM0_Msk << n;
  }
  gclk_give(uint8_t(SERCOM0_GCLK_ID_CORE + n));
  sercom(n)->USART_INT.SERCOM_CTRLA = SERCOM_USART_INT_CTRLA_SWRST_Msk;
  while ((sercom(n)->USART_INT.SERCOM_CTRLA & SERCOM_USART_INT_CTRLA_SWRST_Msk) || sercom(n)->USART_INT.SERCOM_SYNCBUSY) {
  }
  return Err::Ok;
}
// The pad that this pin has on this SERCOM, and the pin connected to it. Negative, with a log line: it has none, or not one of `pads` (bit n: pad n).
int sercom_pin(uint8_t n, PinId pin, uint8_t pads, const char* role, uint8_t config = 0) {
  const PinRoute* r = pin_ok(pin) ? route_of(kSercomPins, pin, n) : nullptr;
  if (!r) {
    if (pin_ok(pin)) log::error("P%c%u does not reach SERCOM%u (%s)", letter(pin), unsigned(pin & 31u), unsigned(n), role);
    else log::error("pin %u: no such pin", unsigned(pin));
    return -1;
  }
  const uint8_t pad = r->signal & 15u;
  if (!(pads >> pad & 1u)) {
    log::error("P%c%u is pad %u of SERCOM%u, which cannot be %s", letter(pin), unsigned(pin & 31u), unsigned(pad), unsigned(n), role);
    return -1;
  }
  pin_function(pin, r->mux, config);
  return pad;
}

// ---- Uart: writes wait for the unit, an interrupt puts what arrives into a ring ----
struct Ring {
  volatile uint8_t buf[VR_UART_RX_BUFFER];
  volatile uint16_t head, tail;
};
Ring g_rings[kSercoms];
bool g_uart_open[kSercoms], g_uart_sent[kSercoms];
uint32_t g_uart_byte_us[kSercoms];
void (*g_uart_isr)(uint8_t) = nullptr;   // set by the first Uart: a program with the console only keeps no rings

void uart_isr(uint8_t port) {
  if (g_use[port] != Use::Uart) return;
  sercom_usart_int_registers_t& u = sercom(port)->USART_INT;
  Ring& r = g_rings[port];
  u.SERCOM_INTFLAG = SERCOM_USART_INT_INTFLAG_ERROR_Msk;
  while (u.SERCOM_INTFLAG & SERCOM_USART_INT_INTFLAG_RXC_Msk) {
    const uint16_t bad = u.SERCOM_STATUS;   // belongs to the byte that DATA gives next
    u.SERCOM_STATUS = bad;
    const uint8_t c = uint8_t(u.SERCOM_DATA);
    const uint16_t next = uint16_t(r.head + 1u == VR_UART_RX_BUFFER ? 0 : r.head + 1u);
    if (next != r.tail) {   // a full ring drops the byte
      r.buf[r.head] = c;
      r.head = next;
    }
  }
}

size_t uart_tx(uint8_t port, const uint8_t* d, size_t n) {
  sercom_usart_int_registers_t& u = sercom(port)->USART_INT;
  for (size_t i = 0; i < n; ++i) {
    if (!(u.SERCOM_INTFLAG & SERCOM_USART_INT_INTFLAG_DRE_Msk)) {
      const uint32_t t0 = micros();
      while (!(u.SERCOM_INTFLAG & SERCOM_USART_INT_INTFLAG_DRE_Msk))
        if (micros() - t0 > 2u * g_uart_byte_us[port] + 1000u) return i;
    }
    u.SERCOM_DATA = d[i];
    g_uart_sent[port] = true;
  }
  return n;
}
bool uart_idle(uint8_t port) { return !g_uart_open[port] || !g_uart_sent[port] || (sercom(port)->USART_INT.SERCOM_INTFLAG & SERCOM_USART_INT_INTFLAG_TXC_Msk); }

Err uart_open(uint8_t port, PinId tx, PinId rx, uint32_t baud) {
  // 16 samples a bit. Arithmetic: f = 48 MHz / 16 * (1 - BAUD / 65536), in steps of 46 Hz. Below 10 kBd the fractional one is closer: f = 48 MHz / 16 / (BAUD + FP / 8).
  const bool fraction = baud < 10000u;
  const uint32_t eighths = (kClock / 2u + baud / 2u) / baud;
  if (baud > kClock / 16u || eighths > 0xFFFFu) {
    log::error("SERCOM%u: %u baud is out of range", unsigned(port), unsigned(baud));
    return Err::Invalid;
  }
  if (Err e = sercom_take(port, Use::Uart); e != Err::Ok) return e;
  int tx_pad = 0, rx_pad = tx == kNoPin ? 0 : 3;
  if (tx != kNoPin && (tx_pad = sercom_pin(port, tx, 0b0101, "TX")) < 0) return Err::Invalid;
  if (rx != kNoPin) {
    port_of(rx).PORT_OUTSET = bit_of(rx);   // pull-up: an open line is idle
    if ((rx_pad = sercom_pin(port, rx, 0b1111, "RX", PORT_PINCFG_PULLEN_Msk)) < 0) return Err::Invalid;
    if (tx != kNoPin && rx_pad == tx_pad) return Err::Invalid;
  }
  sercom_usart_int_registers_t& u = sercom(port)->USART_INT;
  u.SERCOM_CTRLA = SERCOM_USART_INT_CTRLA_MODE_USART_INT_CLK | SERCOM_USART_INT_CTRLA_DORD_Msk | SERCOM_USART_INT_CTRLA_SAMPR(fraction ? 1 : 0) |
                   SERCOM_USART_INT_CTRLA_TXPO(uint32_t(tx_pad) / 2u) | SERCOM_USART_INT_CTRLA_RXPO(uint32_t(rx_pad));
  u.SERCOM_BAUD = uint16_t(fraction ? eighths >> 3 | (eighths & 7u) << 13 : 65536u - uint32_t((uint64_t(baud) * 65536u * 16u + kClock / 2u) / kClock));
  u.SERCOM_CTRLB = (tx != kNoPin ? SERCOM_USART_INT_CTRLB_TXEN_Msk : 0) | (rx != kNoPin ? SERCOM_USART_INT_CTRLB_RXEN_Msk : 0);
  while (u.SERCOM_SYNCBUSY) {
  }
  u.SERCOM_CTRLA |= SERCOM_USART_INT_CTRLA_ENABLE_Msk;
  while (u.SERCOM_SYNCBUSY) {
  }
  g_uart_byte_us[port] = 10000000u / baud + 1u;
  g_uart_open[port] = true;
  g_uart_sent[port] = false;
  return Err::Ok;
}
}  // namespace

Err Uart::begin() {
  if (bus_.port >= kSercoms || baud_ == 0) return Err::Invalid;
  if (g_uart_open[bus_.port] && bus_.port != VR_LOG_UART_PORT) return Err::Ok;
  while (!uart_idle(bus_.port)) {   // the log's last line goes out whole
  }
  const Err e = uart_open(bus_.port, bus_.tx, bus_.rx, baud_);
  if (e != Err::Ok || bus_.rx == kNoPin) return e;
  const IRQn_Type irq = IRQn_Type(SERCOM0_IRQn + bus_.port);
  g_uart_isr = uart_isr;
  sercom(bus_.port)->USART_INT.SERCOM_INTENSET = SERCOM_USART_INT_INTENSET_RXC_Msk;
  NVIC_SetPriority(irq, 2);
  NVIC_EnableIRQ(irq);
  return Err::Ok;
}
size_t Uart::write(const uint8_t* d, size_t n) { return bus_.port >= kSercoms || !g_uart_open[bus_.port] ? 0 : uart_tx(bus_.port, d, n); }
Err Uart::flush(uint32_t timeout_ms) {
  if (bus_.port >= kSercoms || !g_uart_open[bus_.port]) return Err::Invalid;
  const uint32_t t0 = millis();
  while (!uart_idle(bus_.port))   // set after the last stop bit
    if (millis() - t0 > timeout_ms) return Err::Timeout;
  return Err::Ok;
}
size_t Uart::available() {
  if (bus_.port >= kSercoms) return 0;
  const Ring& r = g_rings[bus_.port];
  const int32_t n = int32_t(r.head) - int32_t(r.tail);
  return size_t(n < 0 ? n + VR_UART_RX_BUFFER : n);
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  if (bus_.port >= kSercoms) return 0;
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

// ---- I2c: master, polled. MB is set after a byte that the master sent, SB after one that it received; SCL stays low until the next step ----
namespace {
constexpr uint32_t kI2cWaitUs = 25000;   // the longest a part may stretch the clock (as SMBus: 25 ms)
// DS table 6-1: the pins with an I2C pad. The others can carry a SERCOM's pads 0 and 1 but not drive a bus.
constexpr bool i2c_capable(PinId p) { return p == 8 || p == 9 || p == 12 || p == 13 || p == 16 || p == 17 || p == 22 || p == 23; }

Err i2c_pins(const I2cBus& b) {
  for (PinId p : {b.sda, b.scl})
    if (pin_ok(p) && !i2c_capable(p)) {
      log::error("P%c%u has no I2C pad (PA8, 9, 12, 13, 16, 17, 22 and 23 have)", letter(p), unsigned(p & 31u));
      return Err::Invalid;
    }
  return sercom_pin(b.port, b.sda, 0b0001, "SDA") < 0 || sercom_pin(b.port, b.scl, 0b0010, "SCL") < 0 ? Err::Invalid : Err::Ok;
}
Err i2c_unit(uint8_t port, uint32_t hz) {
  if (const Err e = sercom_take(port, Use::I2c); e != Err::Ok) return e;
  uint32_t clock = kClock;
  if (hz > 1000000u) hz = 1000000u;
  if (hz < 93000u) {   // BAUD has 8 bits for each half
    gclk_make(4, GCLK_GENCTRL_SRC_DFLL48M, 8);
    gclk_give(uint8_t(SERCOM0_GCLK_ID_CORE + port), 4);
    clock /= 8u;
  }
  // A period is BAUD + BAUDLOW + 10 clocks and the time that the lines take to rise (DS 27.6.2.4): never faster than asked.
  uint32_t both = (clock + hz - 1u) / hz - 10u;
  if (both > 510u) both = 510u;
  const uint32_t low = hz > 100000u ? (both * 6u + 9u) / 10u : (both + 1u) / 2u;   // above 100 kHz SCL must be low for longer than high
  sercom_i2cm_registers_t& u = sercom(port)->I2CM;
  u.SERCOM_CTRLA = SERCOM_I2CM_CTRLA_MODE_I2C_MASTER | SERCOM_I2CM_CTRLA_SDAHOLD_450NS |
                   (hz > 400000u ? SERCOM_I2CM_CTRLA_SPEED_FASTPLUS_MODE : SERCOM_I2CM_CTRLA_SPEED_STANDARD_AND_FAST_MODE);
  u.SERCOM_BAUD = SERCOM_I2CM_BAUD_BAUD(both - low) | SERCOM_I2CM_BAUD_BAUDLOW(low);
  u.SERCOM_CTRLA |= SERCOM_I2CM_CTRLA_ENABLE_Msk;
  while (u.SERCOM_SYNCBUSY) {
  }
  u.SERCOM_STATUS = SERCOM_I2CM_STATUS_BUSSTATE(1);   // idle: the unit cannot know after its reset
  while (u.SERCOM_SYNCBUSY) {
  }
  return Err::Ok;
}

struct I2cStep {
  sercom_i2cm_registers_t& u;
  bool started = false;   // the START left the unit
  void sync() {
    while (u.SERCOM_SYNCBUSY) {
    }
  }
  Err wait(uint8_t flag) {   // for `flag`; a read whose address is refused sets MB instead
    const uint32_t t0 = micros();
    uint8_t f;
    while (!((f = u.SERCOM_INTFLAG) & (SERCOM_I2CM_INTFLAG_MB_Msk | SERCOM_I2CM_INTFLAG_SB_Msk)))
      if (micros() - t0 > kI2cWaitUs) return Err::Timeout;
    const uint16_t s = u.SERCOM_STATUS;
    if (s & (SERCOM_I2CM_STATUS_BUSERR_Msk | SERCOM_I2CM_STATUS_ARBLOST_Msk)) return Err::Busy;
    started = true;
    if (!(f & flag) || (flag == SERCOM_I2CM_INTFLAG_MB_Msk && (s & SERCOM_I2CM_STATUS_RXNACK_Msk))) return Err::Nack;
    return Err::Ok;
  }
  Err start(uint8_t addr, bool read) {
    u.SERCOM_ADDR = uint32_t(addr) << 1 | (read ? 1u : 0u);
    return wait(read ? SERCOM_I2CM_INTFLAG_SB_Msk : SERCOM_I2CM_INTFLAG_MB_Msk);
  }
  Err send(const uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      sync();
      u.SERCOM_DATA = d[i];
      if (const Err e = wait(SERCOM_I2CM_INTFLAG_MB_Msk); e != Err::Ok) return e;
    }
    return Err::Ok;
  }
  Err receive(uint8_t* d, size_t n) {
    for (size_t i = 0;;) {
      d[i] = u.SERCOM_DATA;
      if (++i == n) return Err::Ok;   // stop() refuses the last byte
      sync();
      u.SERCOM_CTRLB = SERCOM_I2CM_CTRLB_CMD(2);   // acknowledge it and fetch one more
      if (const Err e = wait(SERCOM_I2CM_INTFLAG_SB_Msk); e != Err::Ok) return e;
    }
  }
  Err stop(Err e) {
    sync();
    u.SERCOM_CTRLB = SERCOM_I2CM_CTRLB_ACKACT_Msk | SERCOM_I2CM_CTRLB_CMD(3);
    const uint32_t t0 = micros();
    while ((u.SERCOM_STATUS & SERCOM_I2CM_STATUS_BUSSTATE_Msk) != SERCOM_I2CM_STATUS_BUSSTATE(1))
      if (micros() - t0 > kI2cWaitUs) return Err::Timeout;
    sync();
    return e;
  }
};

struct I2cLines {   // SDA and SCL as pins that are low or let go
  PinId da, cl;
  explicit I2cLines(const I2cBus& b) : da(b.sda), cl(b.scl) {
    for (PinId p : {da, cl}) pin_input(p, false, false);
  }
  static void drive(PinId p, bool high) {
    if (high) port_of(p).PORT_DIRCLR = bit_of(p);
    else port_of(p).PORT_DIRSET = bit_of(p);
  }
  void scl(bool high) { drive(cl, high); }
  void sda(bool high) { drive(da, high); }
  bool sda_high() const { return level_of(da); }
};
detail::BusLock g_i2c_lock[kSercoms];
detail::StuckBus g_i2c_stuck;

// One transfer. After an error other than a NACK the bus is freed and the unit set up again; a transfer that never started is then sent.
Err i2c_transfer(const I2cBus& bus, uint32_t hz, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, bool writes) {
  if (bus.port >= kSercoms || g_use[bus.port] != Use::I2c) return Err::Invalid;
  detail::BusGuard guard(g_i2c_lock[bus.port], 50);
  if (!guard.ok()) return Err::Busy;
  for (bool again = false;; again = true) {
    I2cStep i{sercom(bus.port)->I2CM};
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
  if (hz_ == 0) return Err::Invalid;
  if (Err e = i2c_unit(bus_.port, hz_); e != Err::Ok) return e;
  g_i2c_lock[bus_.port].create();
  return i2c_pins(bus_);
}
Err I2c::do_write(uint8_t addr, const uint8_t* data, size_t n) { return i2c_transfer(bus_, hz_, addr, data, n, nullptr, 0, true); }
Err I2c::do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  return i2c_transfer(bus_, hz_, addr, w, wn, r, rn, wn != 0);
}

// ---- Spi: master, bytes, polled; chip select is a GPIO ----
namespace {
constexpr uint32_t kSpiMaxHz = 12000000u;   // DS table 36-61: a period of 84 ns at 3.3 V
detail::BusLock g_spi_lock[kSercoms];
uint32_t g_spi_ctrla[kSercoms];   // the pads, without the mode
}  // namespace

Err Spi::begin() {
  if (Err e = sercom_take(bus_.port, Use::Spi); e != Err::Ok) return e;
  const int sck = sercom_pin(bus_.port, bus_.sck, 0b1010, "SCK");
  if (sck < 0) return Err::Invalid;
  // DOPO: MOSI and SCK on pads 0 1, 2 3, 3 1, 0 3
  int mosi = sck == 1 ? 0 : 2, miso = -1;
  if (bus_.mosi != kNoPin && (mosi = sercom_pin(bus_.port, bus_.mosi, sck == 1 ? 0b1001 : 0b0101, "MOSI next to this SCK")) < 0) return Err::Invalid;
  if (bus_.miso != kNoPin) {
    if ((miso = sercom_pin(bus_.port, bus_.miso, uint8_t(~(1u << sck | (bus_.mosi != kNoPin ? 1u << mosi : 0u)) & 15u), "MISO next to these")) < 0) return Err::Invalid;
  } else {
    for (miso = 0; miso == sck || miso == mosi;) ++miso;
  }
  const uint32_t dopo = sck == 1 ? (mosi == 0 ? 0u : 2u) : (mosi == 2 ? 1u : 3u);
  g_spi_ctrla[bus_.port] = SERCOM_SPIM_CTRLA_MODE_SPI_MASTER | SERCOM_SPIM_CTRLA_DOPO(dopo) | SERCOM_SPIM_CTRLA_DIPO(uint32_t(miso));
  g_spi_lock[bus_.port].create();
  return Err::Ok;
}

Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, bool duplex) {
  if (bus_.port >= kSercoms || g_use[bus_.port] != Use::Spi || hz == 0 || (cs != kNoPin && !pin_ok(cs))) return Err::Invalid;
  detail::BusGuard guard(g_spi_lock[bus_.port], 50);   // one CS cycle per task at a time
  if (!guard.ok()) return Err::Busy;
  sercom_spim_registers_t& u = sercom(bus_.port)->SPIM;
  const auto sync = [&u] {
    while (u.SERCOM_SYNCBUSY) {
    }
  };
  if (hz > kSpiMaxHz) hz = kSpiMaxHz;
  const uint32_t ctrla = g_spi_ctrla[bus_.port] | (mode & 2u ? SERCOM_SPIM_CTRLA_CPOL_Msk : 0u) | (mode & 1u ? SERCOM_SPIM_CTRLA_CPHA_Msk : 0u) | SERCOM_SPIM_CTRLA_ENABLE_Msk;
  uint32_t baud = (kClock / 2u + hz - 1u) / hz - 1u;   // SCK = 48 MHz / (2 * (BAUD + 1)): never faster than asked
  if (baud > 255u) baud = 255u;
  if (u.SERCOM_CTRLA != ctrla || u.SERCOM_BAUD != baud) {   // both only while the unit is off
    u.SERCOM_CTRLA = ctrla & ~SERCOM_SPIM_CTRLA_ENABLE_Msk;
    sync();
    u.SERCOM_BAUD = uint8_t(baud);
    u.SERCOM_CTRLB = SERCOM_SPIM_CTRLB_RXEN_Msk;
    sync();
    u.SERCOM_CTRLA = ctrla;
    sync();
  }
  if (cs != kNoPin) {
    if (!is_output(cs)) pin_output(cs, true);   // idle high before the first select
    port_of(cs).PORT_OUTCLR = bit_of(cs);
  }
  Err e = Err::Ok;
  const size_t total = duplex ? wn : wn + rn;
  size_t out = 0, in = 0;
  uint32_t t0 = micros();
  while (in < total) {
    const uint8_t f = u.SERCOM_INTFLAG;
    if (out < total && out - in < 2u && (f & SERCOM_SPIM_INTFLAG_DRE_Msk)) {   // no more on the way than the receive buffer holds
      u.SERCOM_DATA = out < wn && w ? w[out] : 0u;
      ++out;
    }
    if (f & SERCOM_SPIM_INTFLAG_RXC_Msk) {
      const uint8_t b = uint8_t(u.SERCOM_DATA);
      if (r && duplex) r[in] = b;
      else if (r && in >= wn) r[in - wn] = b;
      ++in;
      t0 = micros();
    } else if (micros() - t0 > 25000u) {   // a byte at the slowest clock (94 kHz) takes 85 us
      e = Err::Timeout;
      u.SERCOM_CTRLA = 0;   // the next transfer starts afresh
      sync();
      break;
    }
  }
  if (cs != kNoPin) port_of(cs).PORT_OUTSET = bit_of(cs);
  return e;
}

// ---- AnalogIn, AnalogStream on the ADC: 12 bit at 1.5 MHz, the input halved against half the supply ----
namespace {
constexpr uint32_t kAdcClock = kClock / 32u;   // DS table 36-25: 2.1 MHz at most
constexpr uint8_t kAdcSampling = 11;           // half clocks, and one: 4 us, for sources of some 10 kOhm
detail::BusLock g_adc_lock;
bool g_adc_on = false, g_adc_stream = false;

void adc_sync() {
  while (ADC_REGS->ADC_STATUS & ADC_STATUS_SYNCBUSY_Msk) {
  }
}
std::optional<uint16_t> adc_convert(uint8_t channel) {
  adc_sync();
  ADC_REGS->ADC_INPUTCTRL = ADC_INPUTCTRL_MUXPOS(channel) | ADC_INPUTCTRL_MUXNEG_GND | ADC_INPUTCTRL_GAIN_DIV2;
  adc_sync();
  ADC_REGS->ADC_INTFLAG = ADC_INTFLAG_RESRDY_Msk;
  ADC_REGS->ADC_SWTRIG = ADC_SWTRIG_START_Msk;
  const uint32_t t0 = micros();
  while (!(ADC_REGS->ADC_INTFLAG & ADC_INTFLAG_RESRDY_Msk))
    if (micros() - t0 > 1000u) return std::nullopt;
  adc_sync();
  return uint16_t(ADC_REGS->ADC_RESULT & 0xFFFu);
}
Err adc_open(PinId pin, uint8_t* channel) {
  const PinRoute* r = pin_ok(pin) ? route_of(kAdcPins, pin) : nullptr;
  if (!r) {
    if (pin_ok(pin)) log::error("P%c%u has no ADC input", letter(pin), unsigned(pin & 31u));
    return Err::Invalid;
  }
  port_of(pin).PORT_DIRCLR = bit_of(pin);
  pin_function(pin, r->mux);
  if (!g_adc_on) {
    g_adc_lock.create();
    {
      NoIrq lock;
      PM_REGS->PM_APBCMASK |= PM_APBCMASK_ADC_Msk;
    }
    gclk_give(ADC_GCLK_ID);
    const uint32_t low = OTP4_FUSES_REGS->FUSES_OTP4_WORD_0, high = OTP4_FUSES_REGS->FUSES_OTP4_WORD_1;   // the factory's calibration
    const uint32_t linearity = (low & FUSES_OTP4_WORD_0_ADC_LINEARITY_0_Msk) >> FUSES_OTP4_WORD_0_ADC_LINEARITY_0_Pos | (high & FUSES_OTP4_WORD_1_ADC_LINEARITY_1_Msk) << 5;
    ADC_REGS->ADC_CALIB = uint16_t(ADC_CALIB_LINEARITY_CAL(linearity) | ADC_CALIB_BIAS_CAL((high & FUSES_OTP4_WORD_1_ADC_BIASCAL_Msk) >> FUSES_OTP4_WORD_1_ADC_BIASCAL_Pos));
    ADC_REGS->ADC_REFCTRL = ADC_REFCTRL_REFSEL_INTVCC1;
    ADC_REGS->ADC_SAMPCTRL = ADC_SAMPCTRL_SAMPLEN(kAdcSampling);
    ADC_REGS->ADC_CTRLB = ADC_CTRLB_PRESCALER_DIV32 | ADC_CTRLB_RESSEL_12BIT;
    adc_sync();
    ADC_REGS->ADC_CTRLA = ADC_CTRLA_ENABLE_Msk;
    if (!adc_convert(r->signal)) return Err::Timeout;   // the first one after the start is not to be used (DS 32.6.2.2)
    g_adc_on = true;
  }
  *channel = r->signal;
  return Err::Ok;
}
uint16_t adc_mv(uint16_t raw) { return uint16_t((uint32_t(raw) * 3300u + 2047u) / 4095u); }   // 3.3 V assumed
}  // namespace

Err AnalogIn::begin() { return channel_ != 0xFF ? Err::Ok : adc_open(pin_, &channel_); }
std::optional<uint16_t> AnalogIn::read_raw() {
  if (channel_ == 0xFF || g_adc_stream) return std::nullopt;
  detail::BusGuard guard(g_adc_lock, 50);
  if (!guard.ok()) return std::nullopt;
  return adc_convert(channel_);
}
std::optional<uint16_t> AnalogIn::read_mv() {
  const auto raw = read_raw();
  if (!raw) return std::nullopt;
  return adc_mv(*raw);
}

// A timer's overflow starts each conversion through event channel 0; DMA channel 0 puts the result into the ring. Its descriptor names itself as the next one.
namespace {
struct {
  volatile uint16_t ring[VR_ANALOG_STREAM_SAMPLES];
  alignas(16) dmac_descriptor_registers_t first;
  alignas(16) volatile dmac_descriptor_registers_t now;   // as the unit writes it back when another channel runs, and at the end of a round
} g_stream;
uint16_t stream_head() {   // where the next sample goes
  // While no other channel runs, the count stays in the unit (DS 19.8.1.15) and the written-back one is old.
  const uint32_t active = DMAC_REGS->DMAC_ACTIVE;
  const bool here = (active & DMAC_ACTIVE_ABUSY_Msk) && (active & DMAC_ACTIVE_ID_Msk) == 0;
  const uint16_t left = here ? uint16_t(active >> DMAC_ACTIVE_BTCNT_Pos) : g_stream.now.DMAC_BTCNT;
  return uint16_t(left ? VR_ANALOG_STREAM_SAMPLES - left : 0u);
}
}  // namespace

Err AnalogStream::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 150000u) return Err::Invalid;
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
  const uint32_t spare = (kAdcClock / hz_ - 9u) * 2u;   // half clocks left beside the conversion: the longest sampling time that fits
  adc_sync();
  ADC_REGS->ADC_SAMPCTRL = ADC_SAMPCTRL_SAMPLEN(spare < 63u ? spare : 63u);
  ADC_REGS->ADC_INPUTCTRL = ADC_INPUTCTRL_MUXPOS(channel) | ADC_INPUTCTRL_MUXNEG_GND | ADC_INPUTCTRL_GAIN_DIV2;
  adc_sync();
  ADC_REGS->ADC_EVCTRL = ADC_EVCTRL_STARTEI_Msk;
  ADC_REGS->ADC_INTFLAG = ADC_INTFLAG_RESRDY_Msk;

  g_stream.first.DMAC_BTCTRL = DMAC_BTCTRL_VALID_Msk | DMAC_BTCTRL_BEATSIZE_HWORD | DMAC_BTCTRL_DSTINC_Msk;
  g_stream.first.DMAC_BTCNT = VR_ANALOG_STREAM_SAMPLES;
  g_stream.first.DMAC_SRCADDR = uint32_t(&ADC_REGS->ADC_RESULT);
  g_stream.first.DMAC_DSTADDR = uint32_t(g_stream.ring + VR_ANALOG_STREAM_SAMPLES);   // the address after the last one (DS 19.6.2.7)
  g_stream.first.DMAC_DESCADDR = uint32_t(&g_stream.first);
  g_stream.now.DMAC_BTCNT = 0;
  {
    NoIrq lock;
    PM_REGS->PM_AHBMASK |= PM_AHBMASK_DMAC_Msk;
    PM_REGS->PM_APBBMASK |= PM_APBBMASK_DMAC_Msk;
    PM_REGS->PM_APBCMASK |= PM_APBCMASK_EVSYS_Msk;
  }
  DMAC_REGS->DMAC_BASEADDR = uint32_t(&g_stream.first);
  DMAC_REGS->DMAC_WRBADDR = uint32_t(&g_stream.now);
  DMAC_REGS->DMAC_CTRL = DMAC_CTRL_DMAENABLE_Msk | DMAC_CTRL_LVLEN0_Msk;
  DMAC_REGS->DMAC_CHID = 0;
  DMAC_REGS->DMAC_CHCTRLB = DMAC_CHCTRLB_TRIGSRC(ADC_DMAC_ID_RESRDY) | DMAC_CHCTRLB_TRIGACT_BEAT;
  DMAC_REGS->DMAC_CHCTRLA = DMAC_CHCTRLA_ENABLE_Msk;

  EVSYS_REGS->EVSYS_USER = uint16_t(EVSYS_USER_CHANNEL(1) | EVSYS_USER_USER(EVENT_ID_USER_ADC_START));
  EVSYS_REGS->EVSYS_CHANNEL = EVSYS_CHANNEL_CHANNEL(0) | EVSYS_CHANNEL_PATH_ASYNCHRONOUS | EVSYS_CHANNEL_EVGEN(EVENT_ID_GEN_TC3_OVF + 3u * timer);
  timer_setup(timer, hz_);
  timer_of(timer).TC_EVCTRL = TC_EVCTRL_OVFEO_Msk;
  timer_run(timer, true);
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

// ---- AnalogOut on the DAC, PA2, against the supply ----
Err AnalogOut::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  if (pin_ != 2) {
    if (pin_ok(pin_)) log::error("P%c%u has no DAC (PA2 has)", letter(pin_), unsigned(pin_ & 31u));
    return Err::Invalid;
  }
  {
    NoIrq lock;
    PM_REGS->PM_APBCMASK |= PM_APBCMASK_DAC_Msk;
  }
  gclk_give(DAC_GCLK_ID);
  DAC_REGS->DAC_CTRLB = DAC_CTRLB_REFSEL_AVCC | DAC_CTRLB_EOEN_Msk;
  channel_ = 0;
  write_raw(0);
  while (DAC_REGS->DAC_STATUS & DAC_STATUS_SYNCBUSY_Msk) {
  }
  DAC_REGS->DAC_CTRLA = DAC_CTRLA_ENABLE_Msk;
  while (DAC_REGS->DAC_STATUS & DAC_STATUS_SYNCBUSY_Msk) {
  }
  pin_function(pin_, 1);
  return Err::Ok;
}
bool AnalogOut::write_raw(uint8_t value) {
  if (channel_ == 0xFF) return false;
  while (DAC_REGS->DAC_STATUS & DAC_STATUS_SYNCBUSY_Msk) {
  }
  DAC_REGS->DAC_DATA = uint16_t(value * 4u + (value >> 6));   // 10 bit: 255 is 1023
  return true;
}
bool AnalogOut::write_mv(uint16_t mv) { return write_raw(uint8_t(mv >= 3300 ? 255 : (uint32_t(mv) * 255 + 1650) / 3300)); }

// ---- Pwm on TCC0 (four channels), TCC1 and TCC2 (two): up to PER, high below the channel's CC. Changes act at the end of the period ----
// Most pins reach one unit and some two. Whoever begins first must not take the only channel of a later pin, so each further pin may move others.
namespace {
struct PwmUnit {
  uint32_t hz, presc, top;   // hz 0: free
  uint16_t permille[4];
};
struct PwmPin {
  const PinRoute* route;
  uint32_t hz;
  uint16_t permille;
  PinId pin;
};
PwmUnit g_pwm[3];
PwmPin g_pwm_pins[8];   // in the order they began; as many as there are channels
uint8_t g_pwm_count = 0;
constexpr uint8_t kPwmChannels[3] = {4, 2, 2};
uint8_t pwm_unit(const PinRoute* r) { return r->signal >> 4; }
uint8_t pwm_channel(const PinRoute* r) { return (r->signal & 15u) % kPwmChannels[pwm_unit(r)]; }
tcc_registers_t& tcc_of(uint8_t n) { return *reinterpret_cast<tcc_registers_t*>(0x42002000u + n * 0x400u); }
void tcc_sync(tcc_registers_t& t) {
  while (t.TCC_SYNCBUSY) {
  }
}
bool pwm_clock(uint8_t unit, uint32_t hz, uint32_t* presc, uint32_t* top) {
  return hz != 0 && hz <= kClock / 100u && divide((kClock + hz / 2u) / hz, unit == 2 ? 65536u : 1u << 24, presc, top);   // steps of 1 % at least
}
uint32_t pwm_high(const PwmUnit& p, uint8_t ch) {   // the rest keeps the product in 32 bits
  return p.top / 1000u * p.permille[ch] + (p.top % 1000u * p.permille[ch] + 500u) / 1000u;
}
void pwm_rate(uint8_t unit, uint32_t hz, uint32_t presc, uint32_t top) {
  PwmUnit& p = g_pwm[unit];
  tcc_registers_t& t = tcc_of(unit);
  const bool stop = p.hz == 0 || presc != p.presc;   // the divider changes only while the counter is off
  p.hz = hz;
  p.presc = presc;
  p.top = top;
  if (stop) {
    t.TCC_CTRLA = 0;
    tcc_sync(t);
    t.TCC_CTRLA = TCC_CTRLA_PRESCALER(presc);
    t.TCC_WAVE = TCC_WAVE_WAVEGEN_NPWM;
    t.TCC_PER = top - 1u;
  } else {
    t.TCC_PERB = top - 1u;
  }
  for (uint8_t ch = 0; ch < kPwmChannels[unit]; ++ch) {
    if (stop) t.TCC_CC[ch] = pwm_high(p, ch);
    else t.TCC_CCB[ch] = pwm_high(p, ch);
  }
  tcc_sync(t);
  if (stop) t.TCC_CTRLA |= TCC_CTRLA_ENABLE_Msk;
  tcc_sync(t);
}

// A route for every pin from i on: one rate for each unit, one pin for each channel. Each pin's present route is tried first.
bool pwm_fit(uint8_t i, const PinRoute** got) {
  if (i == g_pwm_count) return true;
  const PwmPin& p = g_pwm_pins[i];
  constexpr int kRoutes = sizeof(kTccPins) / sizeof(kTccPins[0]);
  for (int n = -1; n < kRoutes; ++n) {
    const PinRoute* r = n < 0 ? p.route : &kTccPins[n];
    if (!r || r->pin != p.pin) continue;
    bool ok = true;
    for (uint8_t k = 0; k < i && ok; ++k)
      ok = pwm_unit(r) != pwm_unit(got[k]) || (g_pwm_pins[k].hz == p.hz && pwm_channel(r) != pwm_channel(got[k]));
    uint32_t presc, top;
    if (!ok || !pwm_clock(pwm_unit(r), p.hz, &presc, &top)) continue;
    got[i] = r;
    if (pwm_fit(uint8_t(i + 1), got)) return true;
  }
  return false;
}
void pwm_apply(const PinRoute* const* got) {
  for (uint8_t u = 0; u < 3; ++u) {
    uint32_t hz = 0, presc, top;
    for (uint16_t& d : g_pwm[u].permille) d = 0;
    for (uint8_t i = 0; i < g_pwm_count; ++i)
      if (pwm_unit(got[i]) == u) {
        hz = g_pwm_pins[i].hz;
        g_pwm[u].permille[pwm_channel(got[i])] = g_pwm_pins[i].permille;
      }
    if (hz == 0) {
      g_pwm[u].hz = 0;
      continue;
    }
    if (g_pwm[u].hz == 0) {
      {
        NoIrq lock;
        PM_REGS->PM_APBCMASK |= PM_APBCMASK_TCC0_Msk << u;
      }
      gclk_give(u == 2 ? GCLK_CLKCTRL_ID_TCC2_TC3_Val : GCLK_CLKCTRL_ID_TCC0_TCC1_Val);
    }
    pwm_clock(u, hz, &presc, &top);
    pwm_rate(u, hz, presc, top);
  }
  for (uint8_t i = 0; i < g_pwm_count; ++i) {
    PwmPin& p = g_pwm_pins[i];
    if (p.route != got[i]) pin_function(p.pin, got[i]->mux);
    p.route = got[i];
  }
}
}  // namespace

Err Pwm::begin() {
  if (timer_ != 0xFF) return Err::Ok;
  if (!pin_ok(pin_)) return Err::Invalid;
  bool any = false, twice = false;
  uint32_t presc = 0, top = 0;
  for (const PinRoute& r : kTccPins) {
    if (r.pin != pin_) continue;
    any = true;
    if (!pwm_clock(r.signal >> 4, hz_, &presc, &top)) return Err::Invalid;
  }
  if (!any) {
    log::error("P%c%u has no PWM output", letter(pin_), unsigned(pin_ & 31u));
    return Err::Invalid;
  }
  for (uint8_t i = 0; i < g_pwm_count; ++i) twice = twice || g_pwm_pins[i].pin == pin_;
  const PinRoute* got[8];
  bool fits = false;
  if (!twice && g_pwm_count < 8) {
    g_pwm_pins[g_pwm_count++] = {nullptr, hz_, 0, pin_};
    fits = pwm_fit(0, got);
    if (!fits) --g_pwm_count;
  }
  if (!fits) {
    log::error("P%c%u: its PWM unit is in use at another frequency, or its channel by another pin", letter(pin_), unsigned(pin_ & 31u));
    return Err::Busy;
  }
  pwm_apply(got);
  channel_ = uint8_t(g_pwm_count - 1u);   // of g_pwm_pins
  timer_ = 0;
  return Err::Ok;
}
bool Pwm::set_duty_permille(uint16_t permille) {
  if (timer_ == 0xFF) return false;
  PwmPin& pin = g_pwm_pins[channel_];
  const uint8_t unit = pwm_unit(pin.route), ch = pwm_channel(pin.route);
  pin.permille = g_pwm[unit].permille[ch] = permille > 1000 ? 1000 : permille;
  tcc_registers_t& t = tcc_of(unit);
  tcc_sync(t);
  t.TCC_CCB[ch] = pwm_high(g_pwm[unit], ch);   // above PER at full duty: it never goes low
  return true;
}
Err Pwm::set_hz(uint32_t hz) {
  uint32_t presc, top;
  if (timer_ == 0xFF) return Err::Invalid;
  const uint8_t unit = pwm_unit(g_pwm_pins[channel_].route);
  if (!pwm_clock(unit, hz, &presc, &top)) return Err::Invalid;
  pwm_rate(unit, hz, presc, top);
  for (uint8_t i = 0; i < g_pwm_count; ++i)
    if (pwm_unit(g_pwm_pins[i].route) == unit) g_pwm_pins[i].hz = hz;
  hz_ = hz;
  return Err::Ok;
}
}  // namespace verino

#include "soft_counter.h"   // vr::Counter and vr::Encoder on pin interrupts
namespace verino {
bool soft::level(PinId id) { return level_of(id); }
Err soft::input(PinId id) {
  if (!pin_ok(id)) return Err::Invalid;
  pin_input(id, true, true);
  return Err::Ok;
}
void soft::on_edge(PinId id, void (*cb)(void*), void* ctx, uint8_t edge) { pin_attach(id, cb, ctx, edge); }

// ---- reset reasons, watchdog, sleep, flash ----
namespace {
constexpr uint32_t kMark = 0x51EE9000u;   // plus a sleep::Wake: deep() restarted the chip
[[gnu::section(".noinit")]] volatile uint32_t g_deep_mark;
uint8_t g_cause = 0;
sleep::Wake g_wake = sleep::Wake::PowerOn;
bool g_from_sleep = false, g_ram_kept = false;
constexpr uint8_t kPowerCauses = PM_RCAUSE_POR_Msk | PM_RCAUSE_BOD12_Msk | PM_RCAUSE_BOD33_Msk;

// The RTC counts the crystal's 32768 Hz, or the RC oscillator's (off by 5 % at 3.3 V) while there is none.
constexpr uint32_t kRtcHz = 32768;
volatile bool g_sleep_over = false;
void rtc_sync() {
  while (RTC_REGS->MODE0.RTC_STATUS & RTC_STATUS_SYNCBUSY_Msk) {
  }
}
void rc_on() {   // generator 3: 32768 Hz, always there
  static bool on = false;
  if (!on) gclk_make(3, GCLK_GENCTRL_SRC_OSCULP32K | GCLK_GENCTRL_RUNSTDBY_Msk);
  on = true;
}
void rtc_on() {
  static uint8_t from = 0;
  const uint8_t want = g_crystal ? 1 : 3;
  if (from == want) return;
  from = want;
  if (want == 3) rc_on();
  gclk_give(RTC_GCLK_ID, want);
  rtc_mode0_registers_t& r = RTC_REGS->MODE0;
  rtc_sync();
  r.RTC_CTRL = RTC_MODE0_CTRL_SWRST_Msk;
  while ((r.RTC_CTRL & RTC_MODE0_CTRL_SWRST_Msk) || (r.RTC_STATUS & RTC_STATUS_SYNCBUSY_Msk)) {
  }
  r.RTC_CTRL = RTC_MODE0_CTRL_MODE_COUNT32 | RTC_MODE0_CTRL_PRESCALER_DIV1;
  rtc_sync();
  r.RTC_CTRL |= RTC_MODE0_CTRL_ENABLE_Msk;
  rtc_sync();
  NVIC_SetPriority(RTC_IRQn, 1);
  NVIC_EnableIRQ(RTC_IRQn);
}
uint32_t rtc_now() {
  rtc_sync();
  RTC_REGS->MODE0.RTC_READREQ = RTC_READREQ_RREQ_Msk | RTC_READREQ_ADDR(RTC_MODE0_COUNT_REG_OFST);
  __DSB();
  rtc_sync();
  return RTC_REGS->MODE0.RTC_COUNT;
}

// STANDBY until the time is over or the pin is at its level. SysTick stands still in it; the time is taken from the RTC. Edges on other pins are not seen
// meanwhile (the EIC has no clock then); other interrupts that wake the chip run, and the sleep goes on after them.
Err idle(uint32_t ms, PinId pin, bool wake_level, sleep::Wake* why) {
  uint8_t line = 0xFF;
  if (pin != kNoPin) {
    if ((line = line_of(pin)) == 0xFF) return Err::Invalid;
    if (g_line[line].cb && g_line[line].pin != pin) {
      log::error("sleep: another pin has interrupt line %u", unsigned(line));
      return Err::Busy;
    }
  }
  rtc_on();
  for (uint8_t p = 0; p < kSercoms; ++p) {   // what is being sent goes out first
    const uint32_t t0 = micros();
    while (!uart_idle(p) && micros() - t0 < 4u * g_uart_byte_us[p]) {
    }
  }
  uint8_t config = 0;
  if (line != 0xFF) {
    config = port_of(pin).PORT_PINCFG[pin & 31u];
    NoIrq lock;
    g_wake_line.woke = false;
    g_wake_line.line = line;
    pin_to_eic(pin);
    EIC_REGS->EIC_WAKEUP |= 1u << line;
    line_sense(line, wake_level ? kHigh : kLow);
  }
  if (line != 0xFF) eic_on();

  rtc_mode0_registers_t& r = RTC_REGS->MODE0;
  const uint32_t t0 = micros();
  const uint64_t want = ms ? (uint64_t(ms) * kRtcHz + 999u) / 1000u : ~uint64_t(0);
  uint32_t last = rtc_now();
  uint64_t slept = 0;
  bool by_pin = false;
  while (slept < want && !by_pin) {
    uint32_t part = want - slept > 0x40000000u ? 0x40000000u : uint32_t(want - slept);   // nine hours
    if (part < 12u) part = 12u;   // the alarm needs some clocks to reach the unit
    g_sleep_over = false;
    r.RTC_COMP = last + part;
    rtc_sync();
    r.RTC_INTFLAG = RTC_MODE0_INTFLAG_CMP0_Msk;
    r.RTC_INTENSET = RTC_MODE0_INTENSET_CMP0_Msk;
    for (;;) {
      __disable_irq();   // an interrupt between the check and WFI still ends the WFI
      by_pin = line != 0xFF && (g_wake_line.woke || level_of(pin) == wake_level);
      if (g_sleep_over || by_pin) {
        __enable_irq();
        break;
      }
      systick_look();
      SysTick->CTRL &= ~SysTick_CTRL_TICKINT_Msk;   // a tick that comes on the way into STANDBY is a hard fault (errata)
      SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
      __DSB();
      __WFI();
      SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;   // delay_ms() waits with a plain WFI
      SysTick->CTRL |= SysTick_CTRL_TICKINT_Msk;
      systick_catch_up();
      __enable_irq();
      __ISB();
    }
    const uint32_t now = rtc_now();
    slept += now - last;
    last = now;
  }
  r.RTC_INTENCLR = RTC_MODE0_INTENCLR_CMP0_Msk;
  if (line != 0xFF) {
    NoIrq lock;
    g_wake_line.line = 0xFF;
    EIC_REGS->EIC_WAKEUP &= ~(1u << line);
    line_sense(line, g_line[line].sense);
    if (!g_line[line].cb) port_of(pin).PORT_PINCFG[pin & 31u] = config;
  }

  static uint32_t rest = 0;   // microseconds below one millisecond
  uint32_t k;
  {
    NoIrq lock;
    const uint32_t awake = micros() - t0;   // SysTick has counted that already
    const uint64_t all = slept * 15625u / 512u;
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
  if (wake_pin != kNoPin) pin_input(wake_pin, true, !wake_level);   // holds the idle level meanwhile
  Wake why = Wake::Other;
  if (const Err e = idle(ms, wake_pin, wake_level, &why); e != Err::Ok) return e;
  g_deep_mark = kMark + uint32_t(why);
  __DSB();
  NVIC_SystemReset();
}
}  // namespace sleep

Reset reset_reason() {
  if (g_from_sleep) return Reset::Sleep;
  if (g_cause & PM_RCAUSE_POR_Msk) return Reset::PowerOn;
  if (g_cause & (PM_RCAUSE_BOD12_Msk | PM_RCAUSE_BOD33_Msk)) return Reset::Brownout;
  if (g_cause & PM_RCAUSE_WDT_Msk) return Reset::Watchdog;
  if (g_cause & PM_RCAUSE_SYST_Msk) return Reset::Software;
  if (g_cause & PM_RCAUSE_EXT_Msk) return Reset::Pin;
  return Reset::Other;
}
void restart() { NVIC_SystemReset(); }

namespace {
void wdt_sync() {
  while (WDT_REGS->WDT_STATUS & WDT_STATUS_SYNCBUSY_Msk) {
  }
}
}  // namespace
namespace watchdog {
Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0) return Err::Invalid;
  if (WDT_REGS->WDT_CTRL & WDT_CTRL_ALWAYSON_Msk) return Err::Busy;   // by the chip's fuses
  uint32_t per = 0;   // 8 << per clocks of 1024 Hz; the oscillator may run at 38.0 kHz (DS table 36-53), and still the time is not shorter than asked
  while (per < 12u && (8000u << per) / 1188u < timeout_ms) ++per;
  if (per > 11u) return Err::Invalid;
  wdt_sync();
  WDT_REGS->WDT_CTRL = 0;
  wdt_sync();
  gclk_make(5, GCLK_GENCTRL_SRC_OSCULP32K | GCLK_GENCTRL_RUNSTDBY_Msk, 32);
  gclk_give(WDT_GCLK_ID, 5);
  WDT_REGS->WDT_CONFIG = uint8_t(WDT_CONFIG_PER(per));
  wdt_sync();
  WDT_REGS->WDT_CTRL = WDT_CTRL_ENABLE_Msk;
  wdt_sync();
  return Err::Ok;
}
void feed() {
  if (WDT_REGS->WDT_STATUS & WDT_STATUS_SYNCBUSY_Msk) return;   // the last one is still on its way to the 1 kHz side: a write now would hold the CPU
  WDT_REGS->WDT_CLEAR = WDT_CLEAR_CLEAR_KEY;
}
}  // namespace watchdog

// Runs from RAM with interrupts off: the flash cannot be read while it is written or erased (2.5 ms a page, 6 ms a row), and the CPU would stand still for it.
// It counts the ticks that SysTick gives meanwhile.
[[gnu::section(".ramfunc"), gnu::noinline, gnu::long_call]] static uint32_t flash_run(uint16_t command) {
  uint32_t ticks = 0;
  NVMCTRL_REGS->NVMCTRL_CTRLA = command;
  while (!(NVMCTRL_REGS->NVMCTRL_INTFLAG & NVMCTRL_INTFLAG_READY_Msk))
    if (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) ++ticks;
  return ticks;
}
namespace detail {
bool samd21_flash(uint32_t at, const uint8_t* d);   // stm32_settings.ipp
}
bool detail::samd21_flash(uint32_t at, const uint8_t* d) {   // erases the row at `at`, or writes 32 bytes there
  constexpr uint16_t kBad = NVMCTRL_STATUS_PROGE_Msk | NVMCTRL_STATUS_LOCKE_Msk | NVMCTRL_STATUS_NVME_Msk;
  uint32_t lost;
  bool ok;
  {
    NoIrq lock;
    systick_catch_up();
    [[maybe_unused]] const uint32_t seen = SysTick->CTRL;   // clears COUNTFLAG
    const uint32_t before = (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) ? 1u : 0u;
    NVMCTRL_REGS->NVMCTRL_STATUS = kBad;
    lost = before;
    if (d) {
      lost += flash_run(NVMCTRL_CTRLA_CMD_PBC | NVMCTRL_CTRLA_CMDEX_KEY);
      for (uint32_t i = 0; i < 8; ++i) {   // into the page buffer; the rest of the page stays as it is
        uint32_t w;
        memcpy(&w, d + i * 4u, 4);
        reinterpret_cast<volatile uint32_t*>(at)[i] = w;
      }
    }
    NVMCTRL_REGS->NVMCTRL_ADDR = at / 2u;
    lost += flash_run((d ? NVMCTRL_CTRLA_CMD_WP : NVMCTRL_CTRLA_CMD_ER) | NVMCTRL_CTRLA_CMDEX_KEY);
    ok = !(NVMCTRL_REGS->NVMCTRL_STATUS & kBad);
    flash_run(NVMCTRL_CTRLA_CMD_INVALL | NVMCTRL_CTRLA_CMDEX_KEY);   // the cache has the old bytes
    lost += SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk ? 1u : 0u;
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
  g_cause = PM_REGS->PM_RCAUSE;
  const uint32_t mark = g_deep_mark - kMark;
  g_ram_kept = !(g_cause & kPowerCauses);
  g_deep_mark = 0;
  if ((g_cause & PM_RCAUSE_SYST_Msk) && (mark == uint32_t(sleep::Wake::Timer) || mark == uint32_t(sleep::Wake::Pin))) {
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

void system_init() {   // a bootloader may have set clocks up before
  NVMCTRL_REGS->NVMCTRL_CTRLB = NVMCTRL_CTRLB_RWS(1) | NVMCTRL_CTRLB_MANW_Msk | NVMCTRL_CTRLB_SLEEPPRM_DISABLED;   // one wait state from 24 MHz on
  GCLK_REGS->GCLK_CTRL = GCLK_CTRL_SWRST_Msk;   // everything on OSC8M
  while ((GCLK_REGS->GCLK_CTRL & GCLK_CTRL_SWRST_Msk) || (GCLK_REGS->GCLK_STATUS & GCLK_STATUS_SYNCBUSY_Msk)) {
  }
  dfll_wait();
  SYSCTRL_REGS->SYSCTRL_DFLLCTRL = SYSCTRL_DFLLCTRL_ENABLE_Msk;   // on its own, and not on demand: before any other write (errata)
  dfll_wait();
  const uint32_t cal = (OTP4_FUSES_REGS->FUSES_OTP4_WORD_1 & FUSES_OTP4_WORD_1_DFLL48M_COARSE_CAL_Msk) >> FUSES_OTP4_WORD_1_DFLL48M_COARSE_CAL_Pos;
  SYSCTRL_REGS->SYSCTRL_DFLLVAL = SYSCTRL_DFLLVAL_COARSE(cal == 0x3Fu ? 0x1Fu : cal) | SYSCTRL_DFLLVAL_FINE(512);
  dfll_wait();
  gclk_make(0, GCLK_GENCTRL_SRC_DFLL48M | GCLK_GENCTRL_IDC_Msk);
  constexpr uint16_t kCrystal = SYSCTRL_XOSC32K_STARTUP_CYCLE32768 | SYSCTRL_XOSC32K_XTALEN_Msk | SYSCTRL_XOSC32K_EN32K_Msk | SYSCTRL_XOSC32K_RUNSTDBY_Msk;
  if (SYSCTRL_REGS->SYSCTRL_XOSC32K != (kCrystal | SYSCTRL_XOSC32K_ENABLE_Msk)) {   // only a power-on stops it
    SYSCTRL_REGS->SYSCTRL_XOSC32K = kCrystal;
    SYSCTRL_REGS->SYSCTRL_XOSC32K = kCrystal | SYSCTRL_XOSC32K_ENABLE_Msk;
  }
  g_crystal_wait = true;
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
uint32_t device_id(int word) {   // for vr::net's MAC address: the 128-bit serial number (DS 9.3.3) in two words
  const auto at = [](uint32_t a) { return *reinterpret_cast<const volatile uint32_t*>(a); };
  return word & 1 ? at(0x0080A044u) ^ (at(0x0080A048u) * 31u) : at(0x0080A00Cu) ^ (at(0x0080A040u) * 31u);
}
}  // namespace detail
}  // namespace verino

// Microchip's start-up file calls this between .data/.bss and the C++ constructors (the AutoBegin lists); main() follows.
extern "C" uint32_t __noinit_start, __noinit_end;
extern "C" void _on_reset() {
  verino::boot_reason();
  if (!verino::g_ram_kept)
    for (volatile uint32_t* p = &__noinit_start; p < &__noinit_end; ++p) *p = 0;
}
extern "C" void EIC_Handler() {
  const uint32_t pending = EIC_REGS->EIC_INTFLAG & EIC_REGS->EIC_INTENSET;
  const uint8_t w = verino::g_wake_line.line;
  const bool woke = w != 0xFF && (pending >> w & 1u);
  if (woke) {
    EIC_REGS->EIC_INTENCLR = 1u << w;   // a level goes on asking
    verino::g_wake_line.woke = true;
  }
  EIC_REGS->EIC_INTFLAG = pending;
  for (uint8_t i = 0; i < 16; ++i) {
    const verino::Line& l = verino::g_line[i];
    if (!(pending >> i & 1u) || !l.cb) continue;
    if (!(woke && i == w) || l.sense == verino::kBoth || l.sense == (verino::level_of(l.pin) ? verino::kRise : verino::kFall)) l.cb(l.ctx);   // the edge that woke the chip counts
  }
}
extern "C" void RTC_Handler() {
  RTC_REGS->MODE0.RTC_INTENCLR = RTC_MODE0_INTENCLR_CMP0_Msk;
  RTC_REGS->MODE0.RTC_INTFLAG = RTC_MODE0_INTFLAG_CMP0_Msk;
  verino::g_sleep_over = true;
}
extern "C" void TC3_Handler() { verino::timer_isr(0); }
extern "C" void TC4_Handler() { verino::timer_isr(1); }
extern "C" void TC5_Handler() { verino::timer_isr(2); }
namespace {
void sercom_isr(uint8_t n) {
  if (verino::g_uart_isr) verino::g_uart_isr(n);
}
}  // namespace
extern "C" void SERCOM0_Handler() { sercom_isr(0); }
extern "C" void SERCOM1_Handler() { sercom_isr(1); }
extern "C" void SERCOM2_Handler() { sercom_isr(2); }
extern "C" void SERCOM3_Handler() { sercom_isr(3); }
extern "C" void SERCOM4_Handler() { sercom_isr(4); }
extern "C" void SERCOM5_Handler() { sercom_isr(5); }

extern "C" int _gettimeofday(struct timeval* tv, void*) {
  if (tv) {
    const int64_t ms = verino::detail::wall_clock_ms();
    tv->tv_sec = time_t(ms / 1000);
    tv->tv_usec = suseconds_t((ms % 1000) * 1000);
  }
  return 0;
}
#endif
