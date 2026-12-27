// Nordic nRF52840 backend (change note 0022), straight on the registers of chipdata/nordic/<soc>/include. The units with DMA
// are used: UARTE, TWIM, SPIM. Facts from the nRF52840 Product Specification v1.1 (section numbers below); checked in
// Simora (Renode) only, NOT on a board. Apache-2.0.
//
// PinId = port * 32 + pin: P0.13 is 13, P1.02 is 34. Bus numbers are Nordic's instance numbers and start at 0.
//   TIMER4: millis() and micros(), 1 MHz from the crystal (SysTick stops while the CPU sleeps).   TIMER0..3: vr::Timer.
//   RTC2 on the 32768 Hz clock: vr::sleep.   GPIOTE channels 0..7: pin interrupts, one pin each.
//   I2c 0, 1 = TWIM0, 1; Spi 0..3 = SPIM0..3. Units 0 and 1 are either I2C or SPI, not both.
// EasyDMA reads RAM only: data in flash is copied through a buffer (I2C: up to VR_NRF_I2C_BOUNCE bytes in one write).
//   Counter: a GPIOTE channel, the PPI and one of TIMER0..3.   Encoder: QDEC (one, up to 7800 counts a second).
//   AnalogStream: SAADC with EasyDMA, one of TIMER0..3 and two PPI channels.
//   Pwm: PWM0..3, four pins each with one frequency.   AnalogIn: SAADC, P0.02..P0.05 and P0.28..P0.31.
// Not done yet: BLE and the USB console. A program that uses them does not link.
// Build flags: VR_LOG_UART_PORT and VR_LOG_TX_PIN (console, from chipdata/families.json), VR_NRF_LFCLK_SRC (1 crystal, as
// most boards have it; 0 RC oscillator, up to 5 % off).
#if defined(VR_BACKEND_NRF52)
#include "verino.h"
#include "clock64.h"
#include "wall_clock.h"
#include "verino_sleep.h"
#include "verino_watchdog.h"
#include "i2c_free.h"
#include "nrf.h"
#include "rtos_lock.h"   // bus and log mutexes when the project uses verino_rtos.h

#include <stdarg.h>
#include <string.h>
#include <sys/time.h>

#ifndef VR_LOG_UART_PORT
#define VR_LOG_UART_PORT 0
#endif
#ifndef VR_LOG_TX_PIN
#define VR_LOG_TX_PIN 6
#endif
#ifndef VR_NRF_LFCLK_SRC
#define VR_NRF_LFCLK_SRC 1
#endif
#ifndef VR_NRF_I2C_BOUNCE
#define VR_NRF_I2C_BOUNCE 256
#endif
#ifndef VR_UART_RX_BUFFER
#define VR_UART_RX_BUFFER 256
#endif
static_assert(VR_UART_RX_BUFFER >= 16 && VR_UART_RX_BUFFER <= 4096, "VR_UART_RX_BUFFER: 16 .. 4096 bytes");

#if VR_RTOS_KERNEL
extern "C" void xPortSysTickHandler(void);
#endif
namespace verino {
namespace {
// An event is cleared by a write that takes a few cycles to arrive; reading it back keeps an interrupt from running twice.
inline void clear(volatile uint32_t& event) {
  event = 0;
  [[maybe_unused]] const uint32_t back = event;
}
inline bool in_ram(const void* p) { return (uint32_t(p) >> 28) == 2; }

NRF_GPIO_Type* port_of(PinId id) { return id < 32 ? NRF_P0 : NRF_P1; }
constexpr uint32_t bit_of(PinId id) { return 1u << (id & 31u); }
constexpr bool pin_ok(PinId id) { return id < 48; }   // P0.00..P0.31, P1.00..P1.15
constexpr uint32_t kPullUp = 3u << 2, kPullDown = 1u << 2, kInputOff = 1u << 1, kDirOut = 1u, kDriveOd = 6u << 8;
void pin_cnf(PinId id, uint32_t cnf) { port_of(id)->PIN_CNF[id & 31u] = cnf; }
bool level_of(PinId id) { return port_of(id)->IN & bit_of(id); }

// ---- time: TIMER4 runs free at 1 MHz; compare 0 moves on by 1000 in each interrupt ----
volatile uint32_t g_ms = 0;
volatile uint32_t g_us_off = 0;   // time before TIMER4 last started (light sleep stops it)
detail::BusLock g_bus_lock[4], g_adc_lock, g_log_lock;   // empty without FreeRTOS; TWIM and SPIM of one number are one unit
void tick_isr() {
  clear(NRF_TIMER4->EVENTS_COMPARE[0]);
  uint32_t next = NRF_TIMER4->CC[0];
  do {   // interrupts were off for more than 1 ms: catch up
    ++g_ms;
#if VR_RTOS_KERNEL
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) xPortSysTickHandler();
#endif
    next += 1000;
    NRF_TIMER4->CC[0] = next;
    NRF_TIMER4->TASKS_CAPTURE[2] = 1;
  } while (int32_t(NRF_TIMER4->CC[2] - next) >= 0);
}
uint32_t timer_us(uint8_t cc) {
  NRF_TIMER4->TASKS_CAPTURE[cc] = 1;
  return NRF_TIMER4->CC[cc];
}
}  // namespace

NoIrq::NoIrq() : state_(__get_PRIMASK()) { __disable_irq(); }
NoIrq::~NoIrq() {
  if (!state_) __enable_irq();
}

uint32_t millis() { return g_ms; }
uint32_t micros() { return g_us_off + timer_us(1); }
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

// ---- pins (6.9 GPIO, 6.10 GPIOTE) ----
Err Pin::begin() {
  if (!pin_ok(id_)) return Err::Invalid;
  NRF_GPIO_Type* p = port_of(id_);
  switch (mode_) {
    case Output: pin_cnf(id_, kDirOut); break;            // the input buffer stays on, so read() gives the pin's level
    case Input: pin_cnf(id_, 0); break;
    case InputPullup: pin_cnf(id_, kPullUp); break;
    case InputPulldown: pin_cnf(id_, kPullDown); break;
    case OpenDrain: p->OUTCLR = bit_of(id_); pin_cnf(id_, 0); break;   // by direction: output low, or input (released)
  }
  return Err::Ok;
}
void Pin::high() {
  if (mode_ == OpenDrain) port_of(id_)->DIRCLR = bit_of(id_);
  else port_of(id_)->OUTSET = bit_of(id_);
}
void Pin::low() {
  if (mode_ == OpenDrain) port_of(id_)->DIRSET = bit_of(id_);
  else port_of(id_)->OUTCLR = bit_of(id_);
}
void Pin::toggle() {
  NRF_GPIO_Type* p = port_of(id_);
  if (mode_ == OpenDrain) (p->DIR & bit_of(id_)) ? high() : low();
  else (p->OUT & bit_of(id_)) ? low() : high();
}
bool Pin::read() const { return level_of(id_); }

namespace {
struct PinIsr {
  Pin::Callback cb;
  void* ctx;
  uint8_t id;
};
PinIsr g_pin_isr[8];
volatile bool g_port_event = false;   // a pin's SENSE level, for light sleep
void gpiote_isr() {
  for (uint8_t i = 0; i < 8; ++i) {
    if (!NRF_GPIOTE->EVENTS_IN[i]) continue;
    clear(NRF_GPIOTE->EVENTS_IN[i]);
    if (g_pin_isr[i].cb) g_pin_isr[i].cb(g_pin_isr[i].ctx);
  }
  if (NRF_GPIOTE->EVENTS_PORT) {
    clear(NRF_GPIOTE->EVENTS_PORT);
    g_port_event = true;
  }
}
}  // namespace

void Pin::attach(Callback cb, void* ctx, uint8_t edge) {   // edge: 0 falling, 1 rising, 2 both
  if (!pin_ok(id_)) return;
  uint8_t ch = 0xFF;
  for (uint8_t i = 0; i < 8; ++i)
    if (g_pin_isr[i].cb && g_pin_isr[i].id == id_) ch = i;
  if (!cb) {   // detach
    if (ch == 0xFF) return;
    NRF_GPIOTE->INTENCLR = 1u << ch;
    NRF_GPIOTE->CONFIG[ch] = 0;
    g_pin_isr[ch].cb = nullptr;
    return;
  }
  for (uint8_t i = 0; ch == 0xFF && i < 8; ++i)
    if (!g_pin_isr[i].cb) ch = i;
  if (ch == 0xFF) {
    log::error("P%u.%02u: all 8 pin interrupts are in use", unsigned(id_ >> 5), unsigned(id_ & 31u));
    return;
  }
  NRF_GPIOTE->INTENCLR = 1u << ch;
  g_pin_isr[ch] = {cb, ctx, id_};
  NRF_GPIOTE->CONFIG[ch] = 1u | uint32_t(id_) << 8 | (edge == 0 ? 2u : edge == 1 ? 1u : 3u) << 16;   // MODE event
  clear(NRF_GPIOTE->EVENTS_IN[ch]);
  NRF_GPIOTE->INTENSET = 1u << ch;
  NVIC_SetPriority(GPIOTE_IRQn, 3);
  NVIC_EnableIRQ(GPIOTE_IRQn);
}
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }

// ---- vr::Timer on TIMER0..3: free running at 16 MHz, the compare moves on by one period in each interrupt ----
namespace {
struct TimerSlot {
  NRF_TIMER_Type* t;
  IRQn_Type irq;
  Timer::Callback cb;
  void* ctx;
  uint32_t period;
};
TimerSlot g_timer[] = {{NRF_TIMER0, TIMER0_IRQn, nullptr, nullptr, 0}, {NRF_TIMER1, TIMER1_IRQn, nullptr, nullptr, 0},
                       {NRF_TIMER2, TIMER2_IRQn, nullptr, nullptr, 0}, {NRF_TIMER3, TIMER3_IRQn, nullptr, nullptr, 0}};
uint8_t g_timers_used = 0;
void timer_isr(uint8_t i) {
  TimerSlot& s = g_timer[i];
  clear(s.t->EVENTS_COMPARE[0]);
  uint32_t next = s.t->CC[0] + s.period;
  s.t->TASKS_CAPTURE[1] = 1;
  const uint32_t now = s.t->CC[1];
  if (int32_t(now - next) >= 0) next = now + s.period;   // late by a period or more: missed ones are not made up
  s.t->CC[0] = next;
  if (s.cb) s.cb(s.ctx);
}
void timer_run(TimerSlot& s) {
  s.t->TASKS_CLEAR = 1;
  s.t->CC[0] = s.period;
  clear(s.t->EVENTS_COMPARE[0]);
  s.t->TASKS_START = 1;
}
}  // namespace

Err Timer::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 100000u) return Err::Invalid;
  if (g_timers_used >= sizeof g_timer / sizeof g_timer[0]) return Err::Busy;
  unit_ = g_timers_used++;
  TimerSlot& s = g_timer[unit_];
  s.cb = cb_;
  s.ctx = ctx_;
  s.period = 16000000u / hz_;
  s.t->MODE = 0;
  s.t->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  s.t->PRESCALER = 0;
  s.t->INTENSET = TIMER_INTENSET_COMPARE0_Msk;
  NVIC_SetPriority(s.irq, 2);
  NVIC_EnableIRQ(s.irq);
  timer_run(s);
  return Err::Ok;
}
void Timer::stop() {
  if (unit_ != 0xFF) g_timer[unit_].t->TASKS_STOP = 1;
}
void Timer::start() {
  if (unit_ == 0xFF) return;
  g_timer[unit_].t->TASKS_STOP = 1;
  timer_run(g_timer[unit_]);
}

// ---- Counter: a GPIOTE event counts a TIMER up through the PPI. Encoder: the QDEC samples both pins every 128 us ----
namespace {
uint8_t g_ppi_used = 0;
void ppi_link(volatile uint32_t& event, volatile uint32_t& task) {   // 20 channels; nothing here can take them all
  const uint8_t n = g_ppi_used++;
  NRF_PPI->CH[n].EEP = uint32_t(&event);
  NRF_PPI->CH[n].TEP = uint32_t(&task);
  NRF_PPI->CHENSET = 1u << n;
}
uint32_t timer_value(uint8_t i) {
  g_timer[i].t->TASKS_CAPTURE[1] = 1;
  return g_timer[i].t->CC[1];
}
bool g_qdec = false;
volatile int32_t g_qdec_total = 0;
void qdec_isr() {   // every 5 ms while the encoder moves: ACC holds 1023 counts at most
  clear(NRF_QDEC->EVENTS_REPORTRDY);
  NRF_QDEC->TASKS_READCLRACC = 1;
  g_qdec_total = g_qdec_total + int32_t(NRF_QDEC->ACCREAD);
}
}  // namespace

Err Counter::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (!pin_ok(pin_)) return Err::Invalid;
  uint8_t ch = 0;
  while (ch < 8 && g_pin_isr[ch].cb) ++ch;
  if (ch == 8 || g_timers_used >= sizeof g_timer / sizeof g_timer[0]) {
    log::error("Counter: no %s left", ch == 8 ? "GPIOTE channel (8, shared with pin interrupts)" : "TIMER (4, shared with vr::Timer)");
    return Err::Busy;
  }
  g_pin_isr[ch] = {[](void*) {}, nullptr, 0xFF};   // taken, without an interrupt
  unit_ = g_timers_used++;
  NRF_TIMER_Type* t = g_timer[unit_].t;
  t->MODE = TIMER_MODE_MODE_Counter;
  t->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  t->TASKS_CLEAR = 1;
  t->TASKS_START = 1;
  pin_cnf(pin_, kPullUp);   // as on the other chips: a tachometer or a switch pulls the line low
  delay_us(5);              // the edge of the pull-up is not a pulse
  ppi_link(NRF_GPIOTE->EVENTS_IN[ch], t->TASKS_COUNT);
  NRF_GPIOTE->CONFIG[ch] = 1u | uint32_t(pin_) << 8 | (edge_ == Edge::Falling ? 2u : edge_ == Edge::Rising ? 1u : 3u) << 16;
  last_ = timer_value(unit_);
  return Err::Ok;
}
uint32_t Counter::count() { return unit_ == 0xFF ? 0 : timer_value(unit_) - last_; }
void Counter::reset() {
  if (unit_ != 0xFF) last_ = timer_value(unit_);
}

Err Encoder::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (!pin_ok(a_) || !pin_ok(b_)) return Err::Invalid;
  if (g_qdec) {
    log::error("Encoder: this chip has one quadrature decoder (QDEC)");
    return Err::Busy;
  }
  g_qdec = true;
  pin_cnf(a_, kPullUp);
  pin_cnf(b_, kPullUp);
  delay_us(5);
  NRF_QDEC->PSEL.A = b_;   // the QDEC counts up when its B leads; here A leads, as on the other chips
  NRF_QDEC->PSEL.B = a_;
  NRF_QDEC->SAMPLEPER = QDEC_SAMPLEPER_SAMPLEPER_128us;
  NRF_QDEC->REPORTPER = QDEC_REPORTPER_REPORTPER_40Smpl;
  NRF_QDEC->ENABLE = 1;
  NRF_QDEC->INTENSET = QDEC_INTENSET_REPORTRDY_Msk;
  NVIC_SetPriority(QDEC_IRQn, 3);
  NVIC_EnableIRQ(QDEC_IRQn);
  NRF_QDEC->TASKS_START = 1;
  unit_ = 0;
  return Err::Ok;
}
int32_t Encoder::position() {
  if (unit_ == 0xFF) return 0;
  const uint32_t off = __get_PRIMASK();
  __disable_irq();
  qdec_isr();   // what has been counted since the last report
  const int32_t p = g_qdec_total;
  if (!off) __enable_irq();
  return int32_t(uint32_t(p) - last_);
}
void Encoder::reset() {
  if (unit_ != 0xFF) last_ += uint32_t(position());
}

// ---- AnalogIn on the SAADC (6.23), channel 0, one conversion at a time ----
namespace {
bool saadc_wait(volatile uint32_t& event) {
  const uint32_t t0 = micros();
  while (!event)
    if (micros() - t0 > 10000u) return event != 0;
  return true;
}

// Reference and gain so that full scale (4096) is VDD, as VDDA on STM32, or 3.6 V on the internal 0.6 V reference.
enum class Scale : uint32_t { Vdd = 2u << 8 | 1u << 12, Mv3600 = 0 };

bool g_stream_on = false;   // an AnalogStream owns the SAADC

std::optional<uint16_t> saadc_read(uint8_t ain, Scale scale) {
  static volatile int16_t result;
  if (g_stream_on) return std::nullopt;
  NRF_SAADC->ENABLE = 1;
  NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;
  NRF_SAADC->CH[0].PSELP = ain + 1u;
  NRF_SAADC->CH[0].CONFIG = uint32_t(scale) | SAADC_CH_CONFIG_TACQ_10us << SAADC_CH_CONFIG_TACQ_Pos;   // sources to 100 kOhm
  NRF_SAADC->RESULT.PTR = uint32_t(&result);
  NRF_SAADC->RESULT.MAXCNT = 1;
  clear(NRF_SAADC->EVENTS_STARTED);
  clear(NRF_SAADC->EVENTS_END);
  clear(NRF_SAADC->EVENTS_STOPPED);
  NRF_SAADC->TASKS_START = 1;
  bool ok = saadc_wait(NRF_SAADC->EVENTS_STARTED);
  if (ok) {
    NRF_SAADC->TASKS_SAMPLE = 1;
    ok = saadc_wait(NRF_SAADC->EVENTS_END);
  }
  NRF_SAADC->TASKS_STOP = 1;
  saadc_wait(NRF_SAADC->EVENTS_STOPPED);
  NRF_SAADC->ENABLE = 0;
  if (!ok) return std::nullopt;
  const int16_t v = result;           // noise and offset can give a small negative number at 0 V
  return uint16_t(v < 0 ? 0 : v);
}
}  // namespace

namespace {
Err saadc_open(PinId pin, uint8_t* channel) {
  static bool calibrated = false;
  uint8_t ain = 0xFF;
  if (pin >= 2 && pin <= 5) ain = uint8_t(pin - 2);           // P0.02..P0.05: AIN0..3
  else if (pin >= 28 && pin <= 31) ain = uint8_t(pin - 24);   // P0.28..P0.31: AIN4..7
  if (ain == 0xFF) {
    log::error("P%u.%02u has no ADC input (P0.02..P0.05, P0.28..P0.31)", unsigned(pin >> 5), unsigned(pin & 31u));
    return Err::Invalid;
  }
  pin_cnf(pin, kInputOff);
  if (!calibrated && !g_stream_on) {                  // the offset moves with temperature: once per start here
    NRF_SAADC->ENABLE = 1;
    clear(NRF_SAADC->EVENTS_CALIBRATEDONE);
    NRF_SAADC->TASKS_CALIBRATEOFFSET = 1;
    calibrated = saadc_wait(NRF_SAADC->EVENTS_CALIBRATEDONE);
    NRF_SAADC->ENABLE = 0;
    if (!calibrated) return Err::Timeout;
  }
  *channel = ain;
  return Err::Ok;
}
}  // namespace

Err AnalogIn::begin() { return channel_ != 0xFF ? Err::Ok : saadc_open(pin_, &channel_); }
std::optional<uint16_t> AnalogIn::read_raw() {
  if (channel_ == 0xFF) return std::nullopt;
  detail::BusGuard guard(g_adc_lock, 50);
  if (!guard.ok()) return std::nullopt;
  return saadc_read(channel_, Scale::Vdd);
}
std::optional<uint16_t> AnalogIn::read_mv() {
  if (channel_ == 0xFF) return std::nullopt;
  detail::BusGuard guard(g_adc_lock, 50);
  if (!guard.ok()) return std::nullopt;
  const auto raw = saadc_read(channel_, Scale::Mv3600);
  if (!raw) return std::nullopt;
  return uint16_t((uint32_t(*raw) * 3600u + 2048u) / 4096u);
}

// ---- AnalogStream: a TIMER triggers the SAADC through the PPI, EasyDMA fills the ring in chunks of about 10 ms ----
#ifndef VR_ANALOG_STREAM_SAMPLES
#define VR_ANALOG_STREAM_SAMPLES 256
#endif
static_assert(VR_ANALOG_STREAM_SAMPLES >= 16 && VR_ANALOG_STREAM_SAMPLES <= 32767, "VR_ANALOG_STREAM_SAMPLES: 16 .. 32767");
namespace {
constexpr uint32_t kStreamSize = VR_ANALOG_STREAM_SAMPLES;
struct StreamState {
  int16_t ring[kStreamSize] = {};
  uint16_t chunk = 1;             // samples per DMA buffer; divides the ring
  uint16_t next = 0;              // where the DMA buffer after the current one starts
  volatile uint16_t head = 0;     // end of the last finished buffer
};
StreamState g_stream;
void saadc_isr() {
  StreamState& s = g_stream;
  if (NRF_SAADC->EVENTS_END) {    // the PPI has started the next buffer already
    clear(NRF_SAADC->EVENTS_END);
    s.head = uint16_t((s.head + s.chunk) % kStreamSize);
  }
  if (NRF_SAADC->EVENTS_STARTED) {   // PTR is taken over at START: give the one after it
    clear(NRF_SAADC->EVENTS_STARTED);
    s.next = uint16_t((s.next + s.chunk) % kStreamSize);
    NRF_SAADC->RESULT.PTR = uint32_t(&s.ring[s.next]);
  }
}
}  // namespace

Err AnalogStream::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 200000u) {
    log::error("AnalogStream: %u Hz is outside 1 .. 200000 Hz on this chip", unsigned(hz_));
    return Err::Invalid;
  }
  if (g_stream_on || g_timers_used >= sizeof g_timer / sizeof g_timer[0]) {
    log::error("AnalogStream: %s", g_stream_on ? "one stream at a time on this chip" : "no TIMER left (4, shared with vr::Timer)");
    return Err::Busy;
  }
  uint8_t ain = 0xFF;
  const Err e = saadc_open(pin_, &ain);
  if (e != Err::Ok) return e;
  StreamState& s = g_stream;
  uint32_t chunk = hz_ / 100u;
  if (chunk > kStreamSize / 4u) chunk = kStreamSize / 4u;
  if (chunk == 0) chunk = 1;
  while (kStreamSize % chunk) --chunk;
  s.chunk = uint16_t(chunk);
  static const uint8_t kAcquireUs[] = {3, 5, 10, 15, 20, 40};   // TACQ codes; the longest that fits, 2 us conversion after it
  uint32_t acq = 5;
  while (acq && (kAcquireUs[acq] + 2u) * hz_ >= 1000000u) --acq;
  NRF_SAADC->ENABLE = 1;
  NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;
  NRF_SAADC->CH[0].PSELP = ain + 1u;
  NRF_SAADC->CH[0].CONFIG = uint32_t(Scale::Vdd) | acq << SAADC_CH_CONFIG_TACQ_Pos;
  NRF_SAADC->RESULT.PTR = uint32_t(&s.ring[0]);
  NRF_SAADC->RESULT.MAXCNT = chunk;
  clear(NRF_SAADC->EVENTS_STARTED);
  clear(NRF_SAADC->EVENTS_END);
  g_stream_on = true;
  NRF_SAADC->INTENSET = SAADC_INTENSET_STARTED_Msk | SAADC_INTENSET_END_Msk;
  NVIC_SetPriority(SAADC_IRQn, 2);
  NVIC_EnableIRQ(SAADC_IRQn);
  NRF_TIMER_Type* t = g_timer[g_timers_used++].t;
  t->MODE = 0;
  t->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  t->PRESCALER = 0;
  t->CC[0] = 16000000u / hz_;
  t->SHORTS = TIMER_SHORTS_COMPARE0_CLEAR_Msk;
  ppi_link(NRF_SAADC->EVENTS_END, NRF_SAADC->TASKS_START);
  ppi_link(t->EVENTS_COMPARE[0], NRF_SAADC->TASKS_SAMPLE);
  NRF_SAADC->TASKS_START = 1;
  t->TASKS_CLEAR = 1;
  t->TASKS_START = 1;
  tail_ = 0;
  channel_ = ain;
  return Err::Ok;
}
size_t AnalogStream::available() {
  if (channel_ == 0xFF) return 0;
  return (g_stream.head + kStreamSize - tail_) % kStreamSize;
}
size_t AnalogStream::read(uint16_t* raw, size_t n) {
  const size_t have = available();
  if (n > have) n = have;
  for (size_t k = 0; k < n; ++k) {
    const int16_t v = g_stream.ring[tail_];
    raw[k] = uint16_t(v < 0 ? 0 : v);
    tail_ = uint16_t((tail_ + 1u) % kStreamSize);
  }
  return n;
}
// Full scale is VDD (Scale::Vdd), 3.3 V assumed: AnalogIn::read_mv() measures against the internal reference instead.
uint16_t AnalogStream::to_mv(uint16_t raw) const { return uint16_t((uint32_t(raw) * 3300u + 2048u) / 4096u); }

// ---- Pwm on PWM0..3 (6.17): counts up; the duties of the four channels are one step of a sequence in RAM ----
namespace {
struct PwmUnit {
  NRF_PWM_Type* p;
  uint32_t hz;        // 0: free
  uint16_t top;
  uint8_t used;       // channels
  uint16_t permille[4];
  volatile uint16_t seq[4];
};
PwmUnit g_pwm[] = {{NRF_PWM0, 0, 0, 0, {}, {}}, {NRF_PWM1, 0, 0, 0, {}, {}}, {NRF_PWM2, 0, 0, 0, {}, {}}, {NRF_PWM3, 0, 0, 0, {}, {}}};

// The finest clock whose period fits the 15-bit counter: 4 Hz .. 160 kHz (100 steps of duty there).
bool pwm_clock(uint32_t hz, uint8_t* prescaler, uint16_t* top) {
  if (hz < 4 || hz > 160000u) return false;
  for (uint8_t p = 0; p < 8; ++p) {
    const uint32_t n = ((16000000u >> p) + hz / 2u) / hz;
    if (n > 32767u) continue;
    *prescaler = p;
    *top = uint16_t(n);
    return true;
  }
  return false;
}
// Changed duties act together at the start of the next period.
void pwm_load(PwmUnit& u) {
  for (uint8_t c = 0; c < 4; ++c)
    u.seq[c] = uint16_t(0x8000u | (uint32_t(u.permille[c]) * u.top + 500u) / 1000u);   // bit 15: high first
  u.p->TASKS_SEQSTART[0] = 1;
}
void pwm_stop(PwmUnit& u) {
  clear(u.p->EVENTS_STOPPED);
  u.p->TASKS_STOP = 1;                // at the end of the running period, 250 ms at most
  const uint32_t t0 = millis();
  while (!u.p->EVENTS_STOPPED && millis() - t0 < 300u) {
  }
}
void pwm_config(PwmUnit& u, uint32_t hz, uint8_t prescaler, uint16_t top) {
  u.hz = hz;
  u.top = top;
  u.p->PRESCALER = prescaler;
  u.p->COUNTERTOP = top;
}
}  // namespace

Err Pwm::begin() {
  if (timer_ != 0xFF) return Err::Ok;
  uint8_t prescaler;
  uint16_t top;
  if (!pin_ok(pin_) || !pwm_clock(hz_, &prescaler, &top)) return Err::Invalid;
  uint8_t unit = 0xFF;
  for (uint8_t i = 0; i < 4 && unit == 0xFF; ++i)
    if (g_pwm[i].hz == hz_ && g_pwm[i].used < 4) unit = i;
  for (uint8_t i = 0; i < 4 && unit == 0xFF; ++i)
    if (!g_pwm[i].hz) unit = i;
  if (unit == 0xFF) {
    log::error("P%u.%02u: no PWM unit is free for %u Hz (4 units, 4 pins of one frequency each)", unsigned(pin_ >> 5),
               unsigned(pin_ & 31u), unsigned(hz_));
    return Err::Busy;
  }
  PwmUnit& u = g_pwm[unit];
  port_of(pin_)->OUTCLR = bit_of(pin_);
  pin_cnf(pin_, kDirOut);
  if (u.used) pwm_stop(u);            // PSEL may change only while the unit is off: its other pins skip a period
  u.p->ENABLE = 0;
  if (!u.used) {
    u.p->MODE = 0;
    u.p->LOOP = 0;
    u.p->DECODER = PWM_DECODER_LOAD_Individual;
    u.p->SEQ[0].PTR = uint32_t(u.seq);
    u.p->SEQ[0].CNT = 4;
    u.p->SEQ[0].REFRESH = 0;
    u.p->SEQ[0].ENDDELAY = 0;
    pwm_config(u, hz_, prescaler, top);
  }
  timer_ = unit;
  channel_ = u.used++;
  u.permille[channel_] = 0;
  u.p->PSEL.OUT[channel_] = pin_;
  u.p->ENABLE = 1;
  pwm_load(u);
  return Err::Ok;
}
bool Pwm::set_duty_permille(uint16_t permille) {
  if (timer_ == 0xFF) return false;
  PwmUnit& u = g_pwm[timer_];
  u.permille[channel_] = permille > 1000 ? 1000 : permille;
  pwm_load(u);
  return true;
}
Err Pwm::set_hz(uint32_t hz) {
  uint8_t prescaler;
  uint16_t top;
  if (timer_ == 0xFF || !pwm_clock(hz, &prescaler, &top)) return Err::Invalid;
  PwmUnit& u = g_pwm[timer_];
  if (u.p->PRESCALER != prescaler) pwm_stop(u);   // it acts at once: not in the middle of a period
  pwm_config(u, hz, prescaler, top);
  pwm_load(u);
  hz_ = hz;
  return Err::Ok;
}

// ---- Uart on UARTE0, 1 (6.34): writes wait for the DMA; receiving takes one byte per DMA transfer into a ring, and the
// unit's own FIFO holds what arrives until the interrupt has started the next one ----
namespace {
NRF_UARTE_Type* const kUarts[] = {NRF_UARTE0, NRF_UARTE1};
struct Ring {
  volatile uint8_t buf[VR_UART_RX_BUFFER];
  volatile uint16_t head, tail;
  volatile uint8_t dma;   // where EasyDMA puts the byte
};
Ring g_rings[2];
bool g_uart_open[2];
uint32_t g_uart_baud[2];

uint32_t baud_reg(uint32_t baud) {   // 6.34.9 BAUDRATE: the values Nordic lists, nothing in between
  static constexpr struct { uint32_t baud, reg; } kBauds[] = {
      {1200, 0x0004F000},   {2400, 0x0009D000},   {4800, 0x0013B000},   {9600, 0x00275000},   {14400, 0x003AF000},
      {19200, 0x004EA000},  {28800, 0x0075C000},  {31250, 0x00800000},  {38400, 0x009D0000},  {56000, 0x00E50000},
      {57600, 0x00EB0000},  {76800, 0x013A9000},  {115200, 0x01D60000}, {230400, 0x03B00000}, {250000, 0x04000000},
      {460800, 0x07400000}, {921600, 0x0F000000}, {1000000, 0x10000000}};
  for (const auto& b : kBauds)
    if (b.baud == baud) return b.reg;
  return 0;
}

size_t uart_tx(uint8_t port, const uint8_t* d, size_t n) {
  NRF_UARTE_Type* u = kUarts[port];
  uint8_t bounce[64];
  size_t done = 0;
  while (done < n) {
    size_t chunk = n - done;
    const uint8_t* from = d + done;
    if (!in_ram(from)) {
      if (chunk > sizeof bounce) chunk = sizeof bounce;
      memcpy(bounce, from, chunk);
      from = bounce;
    } else if (chunk > 0xFFFF) {
      chunk = 0xFFFF;
    }
    clear(u->EVENTS_ENDTX);
    u->TXD.PTR = uint32_t(from);
    u->TXD.MAXCNT = uint32_t(chunk);
    u->TASKS_STARTTX = 1;
    const uint32_t t0 = micros();
    const uint32_t limit = uint32_t(uint64_t(chunk) * 10000000u / g_uart_baud[port]) + 10000u;
    for (uint32_t n = 1; !u->EVENTS_ENDTX; ++n)
      if (n % 32 == 0 && micros() - t0 > limit) {
        u->TASKS_STOPTX = 1;
        return done;
      }
    done += chunk;
  }
  return done;
}

void uart_isr(uint8_t port) {
  NRF_UARTE_Type* u = kUarts[port];
  Ring& r = g_rings[port];
  if (u->EVENTS_ERROR) {
    clear(u->EVENTS_ERROR);
    u->ERRORSRC = u->ERRORSRC;
  }
  if (!u->EVENTS_ENDRX) return;
  clear(u->EVENTS_ENDRX);
  if (u->RXD.AMOUNT) {
    const uint16_t next = uint16_t((r.head + 1) % VR_UART_RX_BUFFER);
    if (next != r.tail) {   // a full ring drops the byte
      r.buf[r.head] = r.dma;
      r.head = next;
    }
  }
  u->TASKS_STARTRX = 1;
}

Err uart_open(uint8_t port, PinId tx, PinId rx, uint32_t baud) {
  const uint32_t reg = baud_reg(baud);
  if (!reg) {
    log::error("UARTE%u: %u baud is not one of the chip's rates", unsigned(port), unsigned(baud));
    return Err::Invalid;
  }
  if ((tx != kNoPin && !pin_ok(tx)) || (rx != kNoPin && !pin_ok(rx))) return Err::Invalid;
  NRF_UARTE_Type* u = kUarts[port];
  u->ENABLE = 0;
  if (tx != kNoPin) {
    port_of(tx)->OUTSET = bit_of(tx);
    pin_cnf(tx, kDirOut | kInputOff);
  }
  if (rx != kNoPin) pin_cnf(rx, kPullUp);
  u->PSEL.TXD = tx == kNoPin ? 0xFFFFFFFFu : tx;
  u->PSEL.RXD = rx == kNoPin ? 0xFFFFFFFFu : rx;
  u->PSEL.CTS = u->PSEL.RTS = 0xFFFFFFFFu;
  u->CONFIG = 0;
  u->BAUDRATE = reg;
  g_uart_baud[port] = baud;
  u->ENABLE = UARTE_ENABLE_ENABLE_Enabled;
  if (rx != kNoPin) {
    const IRQn_Type irq = port == 0 ? UARTE0_UART0_IRQn : UARTE1_IRQn;
    u->RXD.PTR = uint32_t(&g_rings[port].dma);
    u->RXD.MAXCNT = 1;
    clear(u->EVENTS_ENDRX);
    u->INTENSET = UARTE_INTENSET_ENDRX_Msk | UARTE_INTENSET_ERROR_Msk;
    NVIC_SetPriority(irq, 4);
    NVIC_EnableIRQ(irq);
    u->TASKS_STARTRX = 1;
  }
  g_uart_open[port] = true;
  return Err::Ok;
}
}  // namespace

Err Uart::begin() {
  if (bus_.port > 1 || baud_ == 0) return Err::Invalid;
  if (g_uart_open[bus_.port] && bus_.port != VR_LOG_UART_PORT) return Err::Ok;
  return uart_open(bus_.port, bus_.tx, bus_.rx, baud_);
}
size_t Uart::write(const uint8_t* d, size_t n) {
  return bus_.port > 1 || !g_uart_open[bus_.port] ? 0 : uart_tx(bus_.port, d, n);
}
Err Uart::flush(uint32_t) { return bus_.port > 1 ? Err::Invalid : Err::Ok; }   // write() returns after the last stop bit
size_t Uart::available() {
  if (bus_.port > 1) return 0;
  const Ring& r = g_rings[bus_.port];
  return size_t(r.head + VR_UART_RX_BUFFER - r.tail) % VR_UART_RX_BUFFER;
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  if (bus_.port > 1) return 0;
  Ring& r = g_rings[bus_.port];
  const uint32_t t0 = millis();
  size_t k = 0;
  while (k < n) {
    if (r.tail != r.head) {
      buf[k++] = r.buf[r.tail];
      r.tail = uint16_t((r.tail + 1) % VR_UART_RX_BUFFER);
    } else if (millis() - t0 >= timeout_ms) {
      break;
    }
  }
  return k;
}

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

// Units 0 and 1 are TWIM or SPIM (one address, one set of pins): the first begin() takes the unit.
enum class Use : uint8_t { None, I2c, Spi };
Use g_unit[2];
Err claim(uint8_t unit, Use use) {
  if (unit > 1) return Err::Ok;
  if (g_unit[unit] != Use::None && g_unit[unit] != use) {
    log::error("I2C%u and SPI%u are one unit of the chip: use another number for one of them", unsigned(unit), unsigned(unit));
    return Err::Busy;
  }
  g_unit[unit] = use;
  return Err::Ok;
}
bool wait_event(volatile uint32_t& event, uint32_t us) {
  const uint32_t t0 = micros();
  for (uint32_t n = 1; !event; ++n)   // the clock (three accesses to TIMER4) every 32nd time only
    if (n % 32 == 0 && micros() - t0 > us) return event != 0;
  return true;
}
}  // namespace

// ---- I2c on TWIM0, 1 (6.31) ----
namespace {
NRF_TWIM_Type* const kTwims[] = {NRF_TWIM0, NRF_TWIM1};
uint32_t twim_hz(uint32_t hz) { return hz >= 400000u ? 400000u : hz >= 250000u ? 250000u : 100000u; }

Err twim_run(uint8_t port, uint32_t hz, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  if (port > 1 || wn > 0xFFFF || rn > 0xFFFF) return Err::Invalid;
  NRF_TWIM_Type* t = kTwims[port];
  static uint8_t bounce[VR_NRF_I2C_BOUNCE];
  if (wn && !in_ram(w)) {   // one transfer cannot be split without a repeated START
    if (wn > sizeof bounce) {
      log::error("I2C%u: %u bytes from flash, at most %u (VR_NRF_I2C_BOUNCE)", unsigned(port), unsigned(wn), unsigned(sizeof bounce));
      return Err::Invalid;
    }
    memcpy(bounce, w, wn);
    w = bounce;
  }
  t->ADDRESS = addr;
  t->ERRORSRC = 7;
  clear(t->EVENTS_STOPPED);
  clear(t->EVENTS_ERROR);
  clear(t->EVENTS_TXSTARTED);
  clear(t->EVENTS_RXSTARTED);
  t->TXD.PTR = uint32_t(w);
  t->TXD.MAXCNT = uint32_t(wn);
  t->RXD.PTR = uint32_t(r);
  t->RXD.MAXCNT = uint32_t(rn);
  t->SHORTS = rn ? (wn ? TWIM_SHORTS_LASTTX_STARTRX_Msk : 0) | TWIM_SHORTS_LASTRX_STOP_Msk
                 : wn ? TWIM_SHORTS_LASTTX_STOP_Msk : 0;
  if (wn || !rn) t->TASKS_STARTTX = 1;
  else t->TASKS_STARTRX = 1;
  const uint32_t limit = uint32_t(uint64_t(wn + rn + 3) * 9000000u / twim_hz(hz)) + 25000u;   // 25 ms of clock stretching
  if (!wn && !rn) {   // the address alone (a bus scan): no LASTTX comes, so STOP is given at once
    wait_event(t->EVENTS_TXSTARTED, 1000);
    t->TASKS_STOP = 1;
  }
  const uint32_t t0 = micros();
  for (uint32_t n = 1; !t->EVENTS_STOPPED && !t->EVENTS_ERROR; ++n)
    if (n % 32 == 0 && micros() - t0 > limit) break;
  if (!t->EVENTS_STOPPED) {   // an error does not end the transfer by itself (6.31.2)
    t->TASKS_RESUME = 1;
    t->TASKS_STOP = 1;
    if (!wait_event(t->EVENTS_STOPPED, 1000)) {   // the bus hangs (SCL held low): start again from a disabled unit
      t->ENABLE = 0;
      t->ENABLE = TWIM_ENABLE_ENABLE_Enabled;
      return Err::Timeout;
    }
  }
  const uint32_t why = t->ERRORSRC;
  if (why & (TWIM_ERRORSRC_ANACK_Msk | TWIM_ERRORSRC_DNACK_Msk)) return Err::Nack;
  if (why) return Err::Busy;
  // AMOUNT of a direction that was not used keeps its last value
  return (!wn || t->TXD.AMOUNT == wn) && (!rn || t->RXD.AMOUNT == rn) ? Err::Ok : Err::Timeout;
}
}  // namespace

namespace {
struct I2cLines {   // SDA and SCL as GPIOs, S0D1 (kDriveOd): the unit is off meanwhile
  PinId da, cl;
  explicit I2cLines(const I2cBus& b) : da(b.sda), cl(b.scl) {
    sda(true);
    scl(true);
    pin_cnf(da, kDirOut | kPullUp | kDriveOd);
    pin_cnf(cl, kDirOut | kPullUp | kDriveOd);
  }
  static void set(PinId p, bool high) { (high ? port_of(p)->OUTSET : port_of(p)->OUTCLR) = 1u << (p & 31u); }
  void scl(bool high) { set(cl, high); }
  void sda(bool high) { set(da, high); }
  bool sda_high() const { return port_of(da)->IN >> (da & 31u) & 1u; }
};
}  // namespace

Err I2c::limit(uint32_t max_hz) {
  if (hz_ <= max_hz) return Err::Ok;
  hz_ = max_hz;
  return begin();   // sets FREQUENCY
}
Err I2c::begin() {
  if (bus_.port > 1 || !pin_ok(bus_.sda) || !pin_ok(bus_.scl)) return Err::Invalid;
  if (Err e = claim(bus_.port, Use::I2c); e != Err::Ok) return e;
  g_bus_lock[bus_.port].create();
  NRF_TWIM_Type* t = kTwims[bus_.port];
  t->ENABLE = 0;
  pin_cnf(bus_.sda, kPullUp | kDriveOd);   // 13 kOhm: enough for a short bus at 100 kHz, boards have their own
  pin_cnf(bus_.scl, kPullUp | kDriveOd);
  t->PSEL.SDA = bus_.sda;
  t->PSEL.SCL = bus_.scl;
  const uint32_t hz = twim_hz(hz_);
  t->FREQUENCY = hz == 400000u ? TWIM_FREQUENCY_FREQUENCY_K400 : hz == 250000u ? TWIM_FREQUENCY_FREQUENCY_K250
                                                                              : TWIM_FREQUENCY_FREQUENCY_K100;
  t->ENABLE = TWIM_ENABLE_ENABLE_Enabled;
  return Err::Ok;
}
Err I2c::do_write(uint8_t addr, const uint8_t* data, size_t n) { return do_write_read(addr, data, n, nullptr, 0); }
Err I2c::do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  if (bus_.port > 1) return Err::Invalid;
  detail::BusGuard guard(g_bus_lock[bus_.port], 50);
  if (!guard.ok()) return Err::Busy;
  static detail::StuckBus stuck;
  NRF_TWIM_Type* t = kTwims[bus_.port];
  const Err e = twim_run(bus_.port, hz_, addr, w, wn, r, rn);
  if (e == Err::Ok || e == Err::Invalid || (port_of(bus_.sda)->IN >> (bus_.sda & 31u) & 1u)) {
    if (e == Err::Ok) stuck.works(bus_.port);
    return e;
  }
  // A part holds SDA low. A transfer that had never started is sent once the bus is free; a write that broke off is not.
  const bool started = t->EVENTS_TXSTARTED || t->EVENTS_RXSTARTED;
  t->ENABLE = 0;
  const bool free = detail::free_i2c_bus(I2cLines{bus_});
  pin_cnf(bus_.sda, kPullUp | kDriveOd);
  pin_cnf(bus_.scl, kPullUp | kDriveOd);
  t->ENABLE = TWIM_ENABLE_ENABLE_Enabled;
  stuck.report(bus_.port, free);
  return free && !started ? twim_run(bus_.port, hz_, addr, w, wn, r, rn) : e;
}

// ---- Spi on SPIM0..3 (6.25): 8 MHz at most, 32 MHz on SPIM3 ----
namespace {
NRF_SPIM_Type* const kSpims[] = {NRF_SPIM0, NRF_SPIM1, NRF_SPIM2, NRF_SPIM3};
struct SpiRate { uint32_t hz, reg; };
constexpr SpiRate kSpiRates[] = {{32000000, SPIM_FREQUENCY_FREQUENCY_M32}, {16000000, SPIM_FREQUENCY_FREQUENCY_M16},
                                 {8000000, SPIM_FREQUENCY_FREQUENCY_M8},   {4000000, SPIM_FREQUENCY_FREQUENCY_M4},
                                 {2000000, SPIM_FREQUENCY_FREQUENCY_M2},   {1000000, SPIM_FREQUENCY_FREQUENCY_M1},
                                 {500000, SPIM_FREQUENCY_FREQUENCY_K500},  {250000, SPIM_FREQUENCY_FREQUENCY_K250},
                                 {125000, SPIM_FREQUENCY_FREQUENCY_K125}};

Err spim_run(NRF_SPIM_Type* s, uint32_t hz, const uint8_t* w, uint8_t* r, size_t n) {   // w or r may be null
  uint8_t bounce[64];
  while (n) {
    size_t chunk = n > 0xFFFF ? 0xFFFF : n;
    const uint8_t* from = w;
    if (w && !in_ram(w)) {
      if (chunk > sizeof bounce) chunk = sizeof bounce;
      memcpy(bounce, w, chunk);
      from = bounce;
    }
    s->TXD.PTR = uint32_t(from);
    s->TXD.MAXCNT = w ? uint32_t(chunk) : 0;
    s->RXD.PTR = uint32_t(r);
    s->RXD.MAXCNT = r ? uint32_t(chunk) : 0;
    clear(s->EVENTS_END);
    s->TASKS_START = 1;
    if (!wait_event(s->EVENTS_END, uint32_t(uint64_t(chunk) * 8000000u / hz) + 10000u)) {
      s->TASKS_STOP = 1;
      return Err::Timeout;
    }
    if (w) w += chunk;
    if (r) r += chunk;
    n -= chunk;
  }
  return Err::Ok;
}
}  // namespace

Err Spi::begin() {
  if (bus_.port > 3 || !pin_ok(bus_.sck)) return Err::Invalid;
  if ((bus_.mosi != kNoPin && !pin_ok(bus_.mosi)) || (bus_.miso != kNoPin && !pin_ok(bus_.miso))) return Err::Invalid;
  if (Err e = claim(bus_.port, Use::Spi); e != Err::Ok) return e;
  g_bus_lock[bus_.port].create();
  NRF_SPIM_Type* s = kSpims[bus_.port];
  s->ENABLE = 0;
  port_of(bus_.sck)->OUTCLR = bit_of(bus_.sck);
  pin_cnf(bus_.sck, kDirOut);
  if (bus_.mosi != kNoPin) pin_cnf(bus_.mosi, kDirOut | kInputOff);
  if (bus_.miso != kNoPin) pin_cnf(bus_.miso, 0);
  s->PSEL.SCK = bus_.sck;
  s->PSEL.MOSI = bus_.mosi == kNoPin ? 0xFFFFFFFFu : bus_.mosi;
  s->PSEL.MISO = bus_.miso == kNoPin ? 0xFFFFFFFFu : bus_.miso;
  s->ORC = 0xFF;                // sent while only receiving, as on STM32
  return Err::Ok;
}

Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, bool duplex) {
  if (bus_.port > 3 || hz == 0 || (cs != kNoPin && !pin_ok(cs))) return Err::Invalid;
  detail::BusGuard guard(g_bus_lock[bus_.port], 50);   // one CS cycle per task at a time
  if (!guard.ok()) return Err::Busy;
  NRF_SPIM_Type* s = kSpims[bus_.port];
  SpiRate rate = kSpiRates[8];
  for (const SpiRate& k : kSpiRates)
    if (k.hz <= hz && (k.hz <= 8000000u || bus_.port == 3)) {
      rate = k;
      break;
    }
  s->ENABLE = 0;
  if (mode & 2) port_of(bus_.sck)->OUTSET = bit_of(bus_.sck);   // SCK idles at CPOL also while the unit is off
  else port_of(bus_.sck)->OUTCLR = bit_of(bus_.sck);
  s->FREQUENCY = rate.reg;
  s->CONFIG = (mode & 1u) << 1 | ((mode >> 1) & 1u) << 2;       // CPHA, CPOL; MSB first
  s->ENABLE = SPIM_ENABLE_ENABLE_Enabled;
  if (cs != kNoPin) {
    port_of(cs)->OUTSET = bit_of(cs);   // idle high before the first select
    pin_cnf(cs, kDirOut);
    port_of(cs)->OUTCLR = bit_of(cs);
  }
  Err e = duplex ? spim_run(s, rate.hz, w, r, wn) : spim_run(s, rate.hz, w, nullptr, wn);
  if (e == Err::Ok && !duplex) e = spim_run(s, rate.hz, nullptr, r, rn);
  if (cs != kNoPin) port_of(cs)->OUTSET = bit_of(cs);
  s->ENABLE = 0;                        // the DMA clock request goes away
  return e;
}

// ---- reset reasons, watchdog (6.36), sleep (5.3) ----
namespace {
constexpr uint8_t kMarkTimer = 0xB1, kMarkPin = 0xB2;   // GPREGRET2: why deep() restarted the chip
uint32_t g_resetreas = 0;
sleep::Wake g_wake = sleep::Wake::PowerOn;
bool g_from_sleep = false;
volatile bool g_rtc_event = false;

// Runs at once from the RC oscillator, on the crystal about 0.25 s later (5.4.2).
void lfclk_start() {
  if (NRF_CLOCK->LFCLKRUN & CLOCK_LFCLKRUN_STATUS_Msk) return;
  NRF_CLOCK->LFCLKSRC = VR_NRF_LFCLK_SRC;
  NRF_CLOCK->TASKS_LFCLKSTART = 1;
}

// Idles in System ON until the time is over or the pin is at its level; the 1 MHz timer and the crystal are off meanwhile
// and the time is taken from RTC2. Other interrupts run and the sleep goes on after them.
sleep::Wake idle(uint32_t ms, PinId pin, bool wake_level) {
  lfclk_start();

  uint32_t cnf = 0;
  if (pin != kNoPin) {
    cnf = port_of(pin)->PIN_CNF[pin & 31u];
    port_of(pin)->LATCH = bit_of(pin);
    clear(NRF_GPIOTE->EVENTS_PORT);
    g_port_event = false;
    NRF_GPIOTE->INTENSET = GPIOTE_INTENSET_PORT_Msk;
    NVIC_SetPriority(GPIOTE_IRQn, 3);
    NVIC_EnableIRQ(GPIOTE_IRQn);
    pin_cnf(pin, (cnf & ~GPIO_PIN_CNF_SENSE_Msk) | (wake_level ? 2u : 3u) << 16);
  }

  // stop the tick: what the timer counted since the last whole millisecond is carried over
  uint32_t since;
  {
    NoIrq lock;
    const uint32_t c = timer_us(1);
    NRF_TIMER4->TASKS_STOP = 1;
    NRF_TIMER4->TASKS_SHUTDOWN = 1;   // STOP alone leaves the timer's clock request on (anomaly 78)
    since = c - (NRF_TIMER4->CC[0] - 1000u);
    g_us_off = g_us_off + c;
  }
  NRF_CLOCK->TASKS_HFCLKSTOP = 1;

  uint64_t want = ms ? (uint64_t(ms) * 32768u + 999u) / 1000u : ~uint64_t(0), slept = 0;
  bool by_pin = false;
  NRF_RTC2->PRESCALER = 0;
  NRF_RTC2->INTENSET = RTC_INTENSET_COMPARE0_Msk;
  NVIC_SetPriority(RTC2_IRQn, 3);
  NVIC_EnableIRQ(RTC2_IRQn);
  while (slept < want && !by_pin) {
    uint32_t part = want - slept > 0x7FFFFFu ? 0x7FFFFFu : uint32_t(want - slept);   // the counter has 24 bits
    if (part < 3) part = 3;                                                          // a compare needs two ticks ahead
    g_rtc_event = false;
    NRF_RTC2->TASKS_CLEAR = 1;
    NRF_RTC2->CC[0] = part;
    clear(NRF_RTC2->EVENTS_COMPARE[0]);
    NRF_RTC2->TASKS_START = 1;
    for (;;) {
      __disable_irq();   // an interrupt between the check and WFI still ends the WFI
      by_pin = pin != kNoPin && (g_port_event || level_of(pin) == wake_level);
      if (g_rtc_event || by_pin) {
        __enable_irq();
        break;
      }
      __WFI();
      __enable_irq();
      __ISB();
    }
    slept += NRF_RTC2->COUNTER;
    NRF_RTC2->TASKS_STOP = 1;
  }
  NRF_RTC2->INTENCLR = RTC_INTENCLR_COMPARE0_Msk;
  if (pin != kNoPin) {
    NRF_GPIOTE->INTENCLR = GPIOTE_INTENCLR_PORT_Msk;
    pin_cnf(pin, cnf);
  }

  NRF_CLOCK->TASKS_HFCLKSTART = 1;
  const uint64_t slept_us = slept * 1000000u / 32768u;
  const uint64_t advance = since + slept_us;
  {
    NoIrq lock;
    g_us_off = g_us_off + uint32_t(slept_us);
    g_ms = g_ms + uint32_t(advance / 1000u);
    const uint32_t next = 1000u - uint32_t(advance % 1000u);
    NRF_TIMER4->TASKS_CLEAR = 1;
    clear(NRF_TIMER4->EVENTS_COMPARE[0]);
    NRF_TIMER4->CC[0] = next < 10u ? 10u : next;
    NRF_TIMER4->TASKS_START = 1;
  }
#if VR_RTOS_KERNEL
  if (detail::rtos_running()) xTaskCatchUpTicks(TickType_t(advance / 1000u));   // every task slept: waits that ran out end now
#endif
  return by_pin ? sleep::Wake::Pin : sleep::Wake::Timer;
}
}  // namespace

namespace sleep {
Wake reason() { return g_wake; }

Err light(uint32_t ms, PinId wake_pin, bool wake_level) {
  if ((ms == kNoTimer && wake_pin == kNoPin) || (wake_pin != kNoPin && !pin_ok(wake_pin))) return Err::Invalid;
  g_wake = idle(ms, wake_pin, wake_level);
  return Err::Ok;
}

Err deep(uint32_t ms, PinId wake_pin, bool wake_level) {
  if ((ms == kNoTimer && wake_pin == kNoPin) || (wake_pin != kNoPin && !pin_ok(wake_pin))) return Err::Invalid;
  if (wake_pin != kNoPin) pin_cnf(wake_pin, wake_level ? kPullDown : kPullUp);   // holds the idle level meanwhile
  if (ms) {
    NRF_POWER->GPREGRET2 = idle(ms, wake_pin, wake_level) == Wake::Pin ? kMarkPin : kMarkTimer;
    NVIC_SystemReset();
  }
  __disable_irq();
  for (auto& bank : NRF_POWER->RAM) bank.POWERSET = 0xFFFF0000u;   // keep all RAM: VR_KEEP
  port_of(wake_pin)->LATCH = bit_of(wake_pin);
  pin_cnf(wake_pin, (wake_level ? kPullDown : kPullUp) | (wake_level ? 2u : 3u) << 16);
  NRF_POWER->SYSTEMOFF = 1;
  __DSB();
  for (;;) __WFE();   // with a debugger attached System OFF is only emulated and the CPU goes on
}
}  // namespace sleep

Reset reset_reason() {
  if (g_from_sleep) return Reset::Sleep;
  if (g_resetreas & POWER_RESETREAS_DOG_Msk) return Reset::Watchdog;
  if (g_resetreas & POWER_RESETREAS_LOCKUP_Msk) return Reset::Panic;
  if (g_resetreas & POWER_RESETREAS_SREQ_Msk) return Reset::Software;
  if (g_resetreas & POWER_RESETREAS_RESETPIN_Msk) return Reset::Pin;
  return g_resetreas ? Reset::Other : Reset::PowerOn;   // no bit: power-on or brownout (5.3.7.9)
}
void restart() {
  NVIC_SystemReset();
}

namespace watchdog {
Err begin(uint32_t timeout_ms) {
  if (timeout_ms == 0 || timeout_ms > 131000000u) return Err::Invalid;
  uint32_t crv = uint32_t(uint64_t(timeout_ms) * 32768u / 1000u);
  crv = crv > 16u ? crv - 1u : 15u;     // timeout = (CRV + 1) / 32768 s, CRV at least 15
  if (NRF_WDT->RUNSTATUS & 1u) {         // running: its registers are locked
    if (NRF_WDT->CRV != crv) return Err::Busy;
    feed();
    return Err::Ok;
  }
  lfclk_start();
  NRF_WDT->CONFIG = WDT_CONFIG_SLEEP_Msk;   // counts while the CPU sleeps, not while a debugger holds it
  NRF_WDT->CRV = crv;
  NRF_WDT->RREN = 1;
  NRF_WDT->TASKS_START = 1;
  return Err::Ok;
}
void feed() { NRF_WDT->RR[0] = WDT_RR_RR_Reload; }
}  // namespace watchdog

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void warn(const char* f, ...) { va_list ap; va_start(ap, f); vlog("W", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); for (;;) {} }
}  // namespace log

#if VR_RTOS
void detail::rtos_locks_create() { g_log_lock.create(); g_adc_lock.create(); }
#endif
namespace detail {
void log_raw(const char* s, size_t n) { uart_tx(VR_LOG_UART_PORT, reinterpret_cast<const uint8_t*>(s), n); }

void system_init() {
  NRF_CLOCK->TASKS_HFCLKSTART = 1;   // the crystal: millis() and the baud rates are exact with it
  lfclk_start();
  NRF_TIMER4->MODE = 0;
  NRF_TIMER4->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  NRF_TIMER4->PRESCALER = 4;         // 16 MHz / 16
  NRF_TIMER4->CC[0] = 1000;
  NRF_TIMER4->INTENSET = TIMER_INTENSET_COMPARE0_Msk;
  NVIC_SetPriority(TIMER4_IRQn, 1);
  NVIC_EnableIRQ(TIMER4_IRQn);
  NRF_TIMER4->TASKS_START = 1;
  uart_open(VR_LOG_UART_PORT, VR_LOG_TX_PIN, kNoPin, 115200);
}
}  // namespace detail

// Before the constructors run: why the chip started, and VR_KEEP variables to zero unless RAM is known to be kept.
void boot_reason() {
  g_resetreas = NRF_POWER->RESETREAS;
  NRF_POWER->RESETREAS = g_resetreas;   // the bits add up until written 1
  const uint8_t mark = uint8_t(NRF_POWER->GPREGRET2);
  NRF_POWER->GPREGRET2 = 0;
  if (g_resetreas & POWER_RESETREAS_OFF_Msk) g_wake = sleep::Wake::Pin;
  else if ((g_resetreas & POWER_RESETREAS_SREQ_Msk) && mark == kMarkTimer) g_wake = sleep::Wake::Timer;
  else if ((g_resetreas & POWER_RESETREAS_SREQ_Msk) && mark == kMarkPin) g_wake = sleep::Wake::Pin;
  g_from_sleep = g_wake != sleep::Wake::PowerOn;
}
}  // namespace verino

// The startup file ends in __START (= vr_start, set by tools/verino_pre.py), after SystemInit() with Nordic's workarounds:
// run the C++ constructors (the AutoBegin lists), then main().
extern "C" int main();
extern "C" void __libc_init_array(void);
extern "C" uint32_t __noinit_start, __noinit_end, __bss_start__, __bss_end__;
extern "C" void vr_start() {
  for (volatile uint32_t* p = &__bss_start__; p < &__bss_end__; ++p) *p = 0;
  verino::boot_reason();
  if (!verino::g_from_sleep && verino::g_resetreas != POWER_RESETREAS_SREQ_Msk)
    for (volatile uint32_t* p = &__noinit_start; p < &__noinit_end; ++p) *p = 0;
  __libc_init_array();
  main();
  for (;;) {}
}
extern "C" void TIMER4_IRQHandler() { verino::tick_isr(); }
extern "C" void SAADC_IRQHandler() { verino::saadc_isr(); }
extern "C" void QDEC_IRQHandler() { verino::qdec_isr(); }
extern "C" void TIMER0_IRQHandler() { verino::timer_isr(0); }
extern "C" void TIMER1_IRQHandler() { verino::timer_isr(1); }
extern "C" void TIMER2_IRQHandler() { verino::timer_isr(2); }
extern "C" void TIMER3_IRQHandler() { verino::timer_isr(3); }
extern "C" void GPIOTE_IRQHandler() { verino::gpiote_isr(); }
extern "C" void UARTE0_UART0_IRQHandler() { verino::uart_isr(0); }
extern "C" void UARTE1_IRQHandler() { verino::uart_isr(1); }
extern "C" void RTC2_IRQHandler() {
  verino::clear(NRF_RTC2->EVENTS_COMPARE[0]);
  verino::g_rtc_event = true;
}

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
uint32_t device_id(int word) { return NRF_FICR->DEVICEID[word & 1]; }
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
