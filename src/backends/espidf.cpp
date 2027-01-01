// ESP-IDF backend (ESP-IDF 5.x: i2c_master, spi_master, uart drivers). Apache-2.0.
// Pins come from the bus descriptors in pins.h; the GPIO matrix routes any pin.
#if defined(ESP_PLATFORM)
#include "verino.h"
#include <stdio.h>
#include <string.h>
#include <atomic>
#include <new>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_private/esp_gpio_reserve.h"   // esp_gpio_revoke: see Pin::begin
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "driver/ledc.h"
#include "driver/gptimer.h"
#if SOC_DAC_SUPPORTED
#include "driver/dac_oneshot.h"
#include "soc/dac_channel.h"
#endif
#if SOC_PCNT_SUPPORTED
#include "driver/pulse_cnt.h"
#endif
#include "soc/soc_caps.h"
#include "rom/ets_sys.h"
#include "rtos_lock.h"

namespace verino {
namespace {
constexpr uint32_t kBusTimeoutMs = 50;
uint32_t g_out[2] = {};  // output latches for toggle(), GPIO 0..63

Err map(esp_err_t e) {
  return e == ESP_OK ? Err::Ok : e == ESP_ERR_TIMEOUT ? Err::Timeout
       : e == ESP_ERR_INVALID_ARG || e == ESP_ERR_INVALID_STATE ? Err::Invalid : Err::Nack;
}
int pin_or_none(PinId p) { return p == kNoPin ? -1 : int(p); }

// I2C: one master bus per port, a device handle per address, added on first use. A list, not a table of fixed size: a bus has room
// for 112 parts. Handles stay (another task may be using one), and two tasks can add at the same time.
struct I2cDev { uint8_t addr; i2c_master_dev_handle_t h; I2cDev* next; };
struct I2cPort {
  i2c_master_bus_handle_t bus = nullptr;
  uint32_t hz = 400000;
  std::atomic<I2cDev*> devs{nullptr};
};
I2cPort g_i2c[SOC_I2C_NUM];

i2c_master_dev_handle_t i2c_dev(uint8_t port, uint8_t addr) {
  if (port >= SOC_I2C_NUM || !g_i2c[port].bus) return nullptr;
  I2cPort& p = g_i2c[port];
  for (I2cDev* d = p.devs.load(std::memory_order_acquire); d; d = d->next) if (d->addr == addr) return d->h;
  i2c_device_config_t c{};
#if CONFIG_IDF_TARGET_ESP32
  c.scl_wait_us = 13000;   // how long a part may stretch the clock: this unit counts to 13.1 ms at most
#else
  c.scl_wait_us = 25000;   // as on the other chips (SMBus: 25 ms); ESP-IDF's own 2 ms end a read that a slow part has not answered yet
#endif
  c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  c.device_address = addr;
  c.scl_speed_hz = p.hz;
  auto* d = new (std::nothrow) I2cDev{addr, nullptr, nullptr};
  if (!d) return nullptr;
  if (i2c_master_bus_add_device(p.bus, &c, &d->h) != ESP_OK) { delete d; return nullptr; }
  d->next = p.devs.load(std::memory_order_relaxed);
  while (!p.devs.compare_exchange_weak(d->next, d, std::memory_order_release, std::memory_order_relaxed)) {}
  return d->h;
}

// SPI: CS is a plain GPIO, so one device handle per (clock, mode) is enough.
struct SpiPort {
  bool ready = false;
  detail::BusLock lock;  // CS is a GPIO and a cycle is up to two transactions: tasks take turns
  struct Dev { uint32_t hz; uint8_t mode; spi_device_handle_t h; } dev[4] = {};   // {}: constant init, so an unused g_spi is dropped
  uint8_t ndev = 0, oldest = 0;
  uint64_t cs_ready = 0;
};
SpiPort g_spi[SOC_SPI_PERIPH_NUM + 1];

// Call it with the port's lock: when there is no room (ESP-IDF's driver takes 3 devices on SPI3 and on the ESP32,
// 6 elsewhere) the oldest handle goes.
spi_device_handle_t spi_dev(uint8_t port, uint32_t hz, uint8_t mode) {
  SpiPort& p = g_spi[port];
  for (uint8_t i = 0; i < p.ndev; ++i)
    if (p.dev[i].hz == hz && p.dev[i].mode == mode) return p.dev[i].h;
  spi_device_interface_config_t c{};
  c.clock_speed_hz = int(hz);
  c.mode = mode;
  c.spics_io_num = -1;
  c.queue_size = 1;
  spi_device_handle_t h = nullptr;
#if CONFIG_IDF_TARGET_ESP32
  constexpr uint8_t room = 3;
#else
  const uint8_t room = port == 3 ? 3 : 4;
#endif
  if (p.ndev < room && spi_bus_add_device(spi_host_device_t(port - 1), &c, &h) == ESP_OK) {
    p.dev[p.ndev++] = {hz, mode, h};
    return h;
  }
  if (!p.ndev) return nullptr;
  if (p.oldest >= p.ndev) p.oldest = 0;
  SpiPort::Dev& d = p.dev[p.oldest];
  if (spi_bus_remove_device(d.h) != ESP_OK) return nullptr;
  if (spi_bus_add_device(spi_host_device_t(port - 1), &c, &h) != ESP_OK) {   // a clock the chip cannot make: the place stays free
    d = p.dev[--p.ndev];
    return nullptr;
  }
  d = {hz, mode, h};
  ++p.oldest;
  return h;
}

void vlog(const char* tag, const char* fmt, va_list ap) {
  char buf[128];
  size_t n = format(buf, sizeof buf, "[%s] ", tag);
  n += vformat(buf + n, sizeof buf - n - 1, fmt, ap);
  if (n > sizeof buf - 2) n = sizeof buf - 2;
  buf[n++] = '\n';
  fwrite(buf, 1, n, stdout);
}
}  // namespace

uint32_t millis() { return uint32_t(esp_timer_get_time() / 1000); }
uint32_t micros() { return uint32_t(esp_timer_get_time()); }
uint64_t millis64() { return uint64_t(esp_timer_get_time()) / 1000; }
uint64_t micros64() { return uint64_t(esp_timer_get_time()); }
// At least ms, at most one tick more. vTaskDelay(n) ends at the n-th tick interrupt, and the first one can
// come at once: with the default 100 Hz tick, vTaskDelay(1) waited 0.8 .. 10 ms and pdMS_TO_TICKS(8) is 0
// (measured in QEMU: delay_ms(8) returned after 0.8 ms, delay_ms(80) after 70.8 ms). So sleep whole ticks
// against a deadline until it has passed. delay_ms(0) only yields to tasks of the same priority.
void delay_ms(uint32_t ms) {
  if (ms == 0) {
    taskYIELD();
    return;
  }
  constexpr int64_t tick_us = 1000000 / configTICK_RATE_HZ;
  const int64_t end = esp_timer_get_time() + int64_t(ms) * 1000;
  for (int64_t left; (left = end - esp_timer_get_time()) > 0;)
    vTaskDelay(TickType_t((left + tick_us - 1) / tick_us));
}
void delay_us(uint32_t us) { ets_delay_us(us); }

namespace { portMUX_TYPE g_irq_mux = portMUX_INITIALIZER_UNLOCKED; }
NoIrq::NoIrq() : state_(0) { portENTER_CRITICAL_SAFE(&g_irq_mux); }
NoIrq::~NoIrq() { portEXIT_CRITICAL_SAFE(&g_irq_mux); }

// gpio_config() reserves every output pin and warns "conflict found for GPIO[n]" when the pin is reserved
// already, which a second begin() of the same Pin did (Verino begins file-scope pins before VR_APP and a driver's
// begin() begins its pins again; set_mode() reconfigures). Pins Verino reserved itself are released first.
namespace { uint64_t g_reserved = 0; }
Err Pin::begin() {
  const uint64_t bit = 1ull << id_;
  if (g_reserved & bit) esp_gpio_revoke(bit);
  gpio_config_t c{};
  c.pin_bit_mask = 1ull << id_;
  c.mode = mode_ == Output ? GPIO_MODE_INPUT_OUTPUT : mode_ == OpenDrain ? GPIO_MODE_INPUT_OUTPUT_OD : GPIO_MODE_INPUT;
  c.pull_up_en = mode_ == InputPullup || mode_ == OpenDrain ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
  if (mode_ == OpenDrain) high();   // released before the driver is enabled: no glitch low on the line
  c.pull_down_en = mode_ == InputPulldown ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
  const bool ok = gpio_config(&c) == ESP_OK;
  g_reserved = mode_ == Output || mode_ == OpenDrain ? g_reserved | bit : g_reserved & ~bit;
  return ok ? Err::Ok : Err::Invalid;
}
void Pin::high() { g_out[id_ >> 5 & 1] |= 1u << (id_ & 31); gpio_set_level(gpio_num_t(id_), 1); }
void Pin::low() { g_out[id_ >> 5 & 1] &= ~(1u << (id_ & 31)); gpio_set_level(gpio_num_t(id_), 0); }
void Pin::toggle() { (g_out[id_ >> 5 & 1] >> (id_ & 31) & 1) ? low() : high(); }
bool Pin::read() const { return gpio_get_level(gpio_num_t(id_)); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }
// One interrupt type per GPIO: the falling and rising callbacks are kept per pin, and the pin's type follows
// them (NEGEDGE, POSEDGE, ANYEDGE through edge_isr, or off). Clearing one edge keeps the other
// (attachInterrupt(FALLING) clears rising; before, that switched the pin to a rising edge with no handler).
namespace {
struct Edges { Pin::Callback fall, rise; void* fall_ctx; void* rise_ctx; };
Edges g_edges[GPIO_NUM_MAX];
void IRAM_ATTR edge_isr(void* arg) {
  const int n = int(reinterpret_cast<intptr_t>(arg));
  const Edges& e = g_edges[n];
  if (gpio_get_level(gpio_num_t(n))) { if (e.rise) e.rise(e.rise_ctx); }
  else if (e.fall) e.fall(e.fall_ctx);
}
void attach_gpio(PinId id_, Pin::Callback cb, void* ctx, uint8_t edge) {
  static bool service = false;
  if (!service) { gpio_install_isr_service(0); service = true; }
  if (id_ >= GPIO_NUM_MAX) return;
  Edges& e = g_edges[id_];
  if (edge) { e.rise = cb; e.rise_ctx = ctx; } else { e.fall = cb; e.fall_ctx = ctx; }
  const gpio_num_t g = gpio_num_t(id_);
  gpio_isr_handler_remove(g);
  if (e.fall && e.rise) {
    gpio_set_intr_type(g, GPIO_INTR_ANYEDGE);
    gpio_isr_handler_add(g, edge_isr, reinterpret_cast<void*>(intptr_t(id_)));
  } else if (e.fall || e.rise) {
    gpio_set_intr_type(g, e.rise ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE);
    gpio_isr_handler_add(g, e.rise ? e.rise : e.fall, e.rise ? e.rise_ctx : e.fall_ctx);
  } else {
    gpio_set_intr_type(g, GPIO_INTR_DISABLE);
  }
}
}  // namespace
void Pin::attach(Callback cb, void* ctx, uint8_t edge) { attach_gpio(id_, cb, ctx, edge); }

// ESP-IDF keeps the speed per device: the ones that spoke already are made again, slower, at their next transfer.
Err I2c::limit(uint32_t max_hz) {
  if (hz_ <= max_hz) return Err::Ok;
  hz_ = max_hz;
  if (bus_.port >= SOC_I2C_NUM) return Err::Invalid;
  I2cPort& p = g_i2c[bus_.port];
  if (!p.bus) return Err::Ok;   // not begun yet: begin() takes this speed
  p.hz = hz_;
  for (I2cDev* d = p.devs.exchange(nullptr); d;) {
    I2cDev* next = d->next;
    i2c_master_bus_rm_device(d->h);
    delete d;
    d = next;
  }
  return Err::Ok;
}
Err I2c::begin() {
  if (bus_.port >= SOC_I2C_NUM) return Err::Invalid;
  I2cPort& p = g_i2c[bus_.port];
  if (p.bus) return Err::Ok;
  p.hz = hz_;
  i2c_master_bus_config_t c{};
  c.i2c_port = i2c_port_num_t(bus_.port);
  c.sda_io_num = gpio_num_t(bus_.sda);
  c.scl_io_num = gpio_num_t(bus_.scl);
  c.clk_source = I2C_CLK_SRC_DEFAULT;
  c.glitch_ignore_cnt = 7;
  c.flags.enable_internal_pullup = true;
  return map(i2c_new_master_bus(&c, &p.bus));
}
Err I2c::do_write(uint8_t addr, const uint8_t* d, size_t n) {
  // A write of no bytes is an address probe (Arduino's beginTransmission + endTransmission, used by
  // Adafruit BusIO); ESP-IDF's transmit refuses it, its probe call does the same on the wire.
  if (n == 0) {
    if (!g_i2c[bus_.port].bus) return Err::Invalid;
    return map(i2c_master_probe(g_i2c[bus_.port].bus, addr, kBusTimeoutMs));
  }
  auto h = i2c_dev(bus_.port, addr);
  if (!h) return Err::Invalid;
  return map(i2c_master_transmit(h, d, n, kBusTimeoutMs));
}
Err I2c::do_write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  auto h = i2c_dev(bus_.port, addr);
  if (!h) return Err::Invalid;
  if (wn == 0) return map(i2c_master_receive(h, r, rn, kBusTimeoutMs));
  return map(i2c_master_transmit_receive(h, w, wn, r, rn, kBusTimeoutMs));
}

// PWM on LEDC, low-speed mode (on every ESP32 type). Timers are shared by Pwm objects with the same
// frequency; the duty resolution is the largest that the 80 MHz APB clock allows, at most 14 bit.
namespace {
struct LedcTimer { uint32_t hz = 0; uint8_t bits = 0; };
LedcTimer g_ledc[LEDC_TIMER_MAX];
uint8_t g_ledc_channels = 0;
struct LedcChannel { uint8_t timer; uint16_t permille; };
LedcChannel g_ledc_ch[LEDC_CHANNEL_MAX];

bool ledc_duty(uint8_t ch) {
  uint32_t top = 1u << g_ledc[g_ledc_ch[ch].timer].bits;
  uint32_t duty = uint32_t((uint64_t(top) * g_ledc_ch[ch].permille + 500) / 1000);   // top = 100 %: LEDC allows it
  return ledc_set_duty(LEDC_LOW_SPEED_MODE, ledc_channel_t(ch), duty) == ESP_OK &&
         ledc_update_duty(LEDC_LOW_SPEED_MODE, ledc_channel_t(ch)) == ESP_OK;
}
}  // namespace

Err Pwm::begin() {
  if (hz_ == 0) return Err::Invalid;
  if (g_ledc_channels >= LEDC_CHANNEL_MAX) {
    log::error("all %u LEDC channels are in use", unsigned(LEDC_CHANNEL_MAX));
    return Err::Busy;
  }
  int t = -1;
  for (int i = 0; i < LEDC_TIMER_MAX && t < 0; ++i)
    if (g_ledc[i].hz == hz_) t = i;
  for (int i = 0; i < LEDC_TIMER_MAX && t < 0; ++i)
    if (g_ledc[i].hz == 0) t = i;
  if (t < 0) {
    log::error("GPIO%u: all %u LEDC timers run at other frequencies", unsigned(pin_), unsigned(LEDC_TIMER_MAX));
    return Err::Busy;
  }
  if (g_ledc[t].hz == 0) {
    uint32_t bits = ledc_find_suitable_duty_resolution(80000000u, hz_);
    if (bits > 14) bits = 14;
    if (bits == 0) {
      log::error("GPIO%u: %u Hz is too fast for LEDC", unsigned(pin_), unsigned(hz_));
      return Err::Invalid;
    }
    ledc_timer_config_t tc{};
    tc.speed_mode = LEDC_LOW_SPEED_MODE;
    tc.duty_resolution = ledc_timer_bit_t(bits);
    tc.timer_num = ledc_timer_t(t);
    tc.freq_hz = hz_;
    tc.clk_cfg = LEDC_AUTO_CLK;
    if (ledc_timer_config(&tc) != ESP_OK) return Err::Invalid;
    g_ledc[t] = {hz_, uint8_t(bits)};
  }
  ledc_channel_config_t cc{};
  cc.gpio_num = pin_;
  cc.speed_mode = LEDC_LOW_SPEED_MODE;
  cc.channel = ledc_channel_t(g_ledc_channels);
  cc.timer_sel = ledc_timer_t(t);
  cc.duty = 0;
  if (ledc_channel_config(&cc) != ESP_OK) return Err::Invalid;
  timer_ = uint8_t(t);
  channel_ = g_ledc_channels++;
  g_ledc_ch[channel_] = {timer_, 0};
  top_ = 1u << g_ledc[t].bits;
  return Err::Ok;
}

bool Pwm::set_duty_permille(uint16_t permille) {
  if (channel_ == 0xFF) return false;
  g_ledc_ch[channel_].permille = permille > 1000 ? 1000 : permille;
  return ledc_duty(channel_);
}

// Another frequency may need another duty resolution (80 MHz / hz counts at most): the timer is set up again
// and every channel on it gets its duty back in counts of the changed resolution.
Err Pwm::set_hz(uint32_t hz) {
  if (channel_ == 0xFF || hz == 0) return Err::Invalid;
  uint32_t bits = ledc_find_suitable_duty_resolution(80000000u, hz);
  if (bits > 14) bits = 14;
  if (bits == 0) return Err::Invalid;
  ledc_timer_config_t tc{};
  tc.speed_mode = LEDC_LOW_SPEED_MODE;
  tc.duty_resolution = ledc_timer_bit_t(bits);
  tc.timer_num = ledc_timer_t(timer_);
  tc.freq_hz = hz;
  tc.clk_cfg = LEDC_AUTO_CLK;
  if (ledc_timer_config(&tc) != ESP_OK) return Err::Invalid;
  g_ledc[timer_] = {hz, uint8_t(bits)};
  for (uint8_t c = 0; c < g_ledc_channels; ++c)
    if (g_ledc_ch[c].timer == timer_) ledc_duty(c);
  top_ = 1u << bits;
  hz_ = hz;
  return Err::Ok;
}

// Counter / Encoder on PCNT. The driver adds the hardware overflows itself (accum_count with watch
// points at both limits); 1 us glitch filter. Chips without PCNT (ESP32-C3) count in software.
#if SOC_PCNT_SUPPORTED
namespace {
constexpr int kPcntLimit = 30000;
pcnt_unit_handle_t g_pcnt[8];
uint8_t g_pcnt_used = 0;

int pcnt_unit_new(pcnt_unit_handle_t& u) {
  if (g_pcnt_used >= sizeof g_pcnt / sizeof g_pcnt[0]) return -1;
  pcnt_unit_config_t uc{};
  uc.low_limit = -kPcntLimit;
  uc.high_limit = kPcntLimit;
  uc.flags.accum_count = 1;
  if (pcnt_new_unit(&uc, &u) != ESP_OK) return -1;
  pcnt_glitch_filter_config_t f{};
  f.max_glitch_ns = 1000;
  pcnt_unit_set_glitch_filter(u, &f);
  pcnt_unit_add_watch_point(u, kPcntLimit);
  pcnt_unit_add_watch_point(u, -kPcntLimit);
  g_pcnt[g_pcnt_used] = u;
  return g_pcnt_used++;
}

bool pcnt_go(pcnt_unit_handle_t u) {
  return pcnt_unit_enable(u) == ESP_OK && pcnt_unit_clear_count(u) == ESP_OK && pcnt_unit_start(u) == ESP_OK;
}

int pcnt_value(uint8_t n) {
  int v = 0;
  if (n < g_pcnt_used) pcnt_unit_get_count(g_pcnt[n], &v);
  return v;
}
}  // namespace

Err Counter::begin() {
  pcnt_unit_handle_t u;
  int n = pcnt_unit_new(u);
  if (n < 0) { log::error("GPIO%u: no PCNT unit left", unsigned(pin_)); return Err::Busy; }
  pcnt_chan_config_t cc{};
  cc.edge_gpio_num = pin_;
  cc.level_gpio_num = -1;
  pcnt_channel_handle_t ch;
  if (pcnt_new_channel(u, &cc, &ch) != ESP_OK) return Err::Invalid;
  auto inc = PCNT_CHANNEL_EDGE_ACTION_INCREASE, hold = PCNT_CHANNEL_EDGE_ACTION_HOLD;
  pcnt_channel_set_edge_action(ch, edge_ == Edge::Falling ? hold : inc, edge_ == Edge::Rising ? hold : inc);
  if (!pcnt_go(u)) return Err::Invalid;
  unit_ = uint8_t(n);
  return Err::Ok;
}
uint32_t Counter::count() { return unit_ == 0xFF ? 0 : uint32_t(pcnt_value(unit_)); }
void Counter::reset() { if (unit_ != 0xFF) pcnt_unit_clear_count(g_pcnt[unit_]); }

// Two channels, as in ESP-IDF's rotary-encoder example: every edge of A and of B counts (x4); A ahead
// of B counts up.
Err Encoder::begin() {
  pcnt_unit_handle_t u;
  int n = pcnt_unit_new(u);
  if (n < 0) { log::error("GPIO%u/%u: no PCNT unit left", unsigned(a_), unsigned(b_)); return Err::Busy; }
  pcnt_chan_config_t ca{}, cb{};
  ca.edge_gpio_num = a_;
  ca.level_gpio_num = b_;
  cb.edge_gpio_num = b_;
  cb.level_gpio_num = a_;
  pcnt_channel_handle_t cha, chb;
  if (pcnt_new_channel(u, &ca, &cha) != ESP_OK || pcnt_new_channel(u, &cb, &chb) != ESP_OK) return Err::Invalid;
  pcnt_channel_set_edge_action(cha, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
  pcnt_channel_set_level_action(cha, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
  pcnt_channel_set_edge_action(chb, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
  pcnt_channel_set_level_action(chb, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
  if (!pcnt_go(u)) return Err::Invalid;
  unit_ = uint8_t(n);
  return Err::Ok;
}
int32_t Encoder::position() { return unit_ == 0xFF ? 0 : int32_t(pcnt_value(unit_)); }
void Encoder::reset() { if (unit_ != 0xFF) pcnt_unit_clear_count(g_pcnt[unit_]); }
#else
}  // namespace verino
#include "soft_counter.h"   // on the GPIO edge interrupts
namespace verino {
bool soft::level(PinId id) { return gpio_get_level(gpio_num_t(id)); }
Err soft::input(PinId id) {
  gpio_config_t c{};
  c.pin_bit_mask = 1ULL << id;
  c.mode = GPIO_MODE_INPUT;
  c.pull_up_en = GPIO_PULLUP_ENABLE;
  return id < GPIO_NUM_MAX && gpio_config(&c) == ESP_OK ? Err::Ok : Err::Invalid;
}
void soft::on_edge(PinId id, void (*cb)(void*), void* ctx, uint8_t edge) {
  if (edge != 1) attach_gpio(id, cb, ctx, 0);
  if (edge != 0) attach_gpio(id, cb, ctx, 1);
}
#endif

#if SOC_DAC_SUPPORTED
// AnalogOut on the 8-bit DAC, one-shot mode. Output 0 .. VDD3P3, not calibrated.
namespace {
dac_oneshot_handle_t g_dac[SOC_DAC_CHAN_NUM];
}  // namespace

Err AnalogOut::begin() {
  if (channel_ != 0xFF) return Err::Ok;
  int ch = pin_ == DAC_CHAN0_GPIO_NUM ? 0 : pin_ == DAC_CHAN1_GPIO_NUM ? 1 : -1;
  if (ch < 0) {
    log::error("GPIO%u: no DAC channel (GPIO%u and GPIO%u have one)", unsigned(pin_), unsigned(DAC_CHAN0_GPIO_NUM),
               unsigned(DAC_CHAN1_GPIO_NUM));
    return Err::Invalid;
  }
  if (g_dac[ch]) return Err::Busy;
  dac_oneshot_config_t c{};
  c.chan_id = dac_channel_t(ch);
  if (dac_oneshot_new_channel(&c, &g_dac[ch]) != ESP_OK) return Err::Busy;
  channel_ = uint8_t(ch);
  return dac_oneshot_output_voltage(g_dac[ch], 0) == ESP_OK ? Err::Ok : Err::Invalid;
}
bool AnalogOut::write_raw(uint8_t value) {
  return channel_ != 0xFF && dac_oneshot_output_voltage(g_dac[channel_], value) == ESP_OK;
}
bool AnalogOut::write_mv(uint16_t mv) { return write_raw(uint8_t(mv >= 3300 ? 255 : (uint32_t(mv) * 255 + 1650) / 3300)); }
#endif

// Timer on gptimer: 1 MHz count, auto-reload alarm. The callback runs in the gptimer interrupt (not
// IRAM-safe: it waits while flash is written, which is fine for 1 Hz .. 100 kHz work).
namespace {
struct TimerSlot { gptimer_handle_t h; Timer::Callback cb; void* ctx; };
TimerSlot g_timers[4];   // ESP32 has 4 gptimers, the others 2; gptimer_new_timer says when none is left
uint8_t g_timers_used = 0;

bool on_alarm(gptimer_handle_t, const gptimer_alarm_event_data_t*, void* arg) {
  const TimerSlot& s = *static_cast<const TimerSlot*>(arg);
  s.cb(s.ctx);
  return false;   // no task woken
}
}  // namespace

Err Timer::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (hz_ == 0 || hz_ > 100000 || !cb_) return Err::Invalid;
  if (g_timers_used >= sizeof g_timers / sizeof g_timers[0]) { log::error("no gptimer left"); return Err::Busy; }
  TimerSlot& s = g_timers[g_timers_used];
  gptimer_config_t c{};
  c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
  c.direction = GPTIMER_COUNT_UP;
  c.resolution_hz = 1000000;
  if (gptimer_new_timer(&c, &s.h) != ESP_OK) { log::error("no gptimer left"); return Err::Busy; }
  s.cb = cb_;
  s.ctx = ctx_;
  gptimer_alarm_config_t a{};
  a.alarm_count = (1000000u + hz_ / 2) / hz_;
  a.reload_count = 0;
  a.flags.auto_reload_on_alarm = 1;
  gptimer_event_callbacks_t cbs{};
  cbs.on_alarm = on_alarm;
  if (gptimer_set_alarm_action(s.h, &a) != ESP_OK || gptimer_register_event_callbacks(s.h, &cbs, &s) != ESP_OK ||
      gptimer_enable(s.h) != ESP_OK || gptimer_start(s.h) != ESP_OK)
    return Err::Invalid;
  unit_ = g_timers_used++;
  return Err::Ok;
}
void Timer::stop() { if (unit_ != 0xFF) gptimer_stop(g_timers[unit_].h); }
void Timer::start() {
  if (unit_ == 0xFF) return;
  gptimer_set_raw_count(g_timers[unit_].h, 0);
  gptimer_start(g_timers[unit_].h);   // ESP_ERR_INVALID_STATE when it runs already: nothing to do
}

// SpiBus.port: 2 = SPI2_HOST, 3 = SPI3_HOST (SPI1 is the flash).
Err Spi::begin() {
  if (bus_.port < 2 || bus_.port > SOC_SPI_PERIPH_NUM) return Err::Invalid;
  SpiPort& p = g_spi[bus_.port];
  if (p.ready) return Err::Ok;
  spi_bus_config_t c{};
  c.sclk_io_num = pin_or_none(bus_.sck);
  c.mosi_io_num = pin_or_none(bus_.mosi);
  c.miso_io_num = pin_or_none(bus_.miso);
  c.quadwp_io_num = -1;
  c.quadhd_io_num = -1;
  c.max_transfer_sz = 4096;
  Err e = map(spi_bus_initialize(spi_host_device_t(bus_.port - 1), &c, SPI_DMA_CH_AUTO));
  p.ready = e == Err::Ok;
  if (p.ready) p.lock.create();
  return e;
}
Err Spi::transfer(PinId cs, uint32_t hz, SpiMode mode, const uint8_t* w, size_t wn, uint8_t* r,
                  size_t rn, bool duplex) {
  if (duplex && wn != rn) return Err::Invalid;
  SpiPort& p = g_spi[bus_.port];
  if (!p.ready) return Err::Invalid;
  if (cs != kNoPin && !(p.cs_ready >> cs & 1)) {
    gpio_set_level(gpio_num_t(cs), 1);
    gpio_set_direction(gpio_num_t(cs), GPIO_MODE_OUTPUT);
    p.cs_ready |= 1ull << cs;
  }
  // Not spi_device_acquire_bus: it only accepts an unbounded wait (D-016). A mutex with a
  // timeout keeps the CS cycle of one task whole.
  detail::BusGuard guard(p.lock, kBusTimeoutMs);
  if (!guard.ok()) return Err::Busy;
  spi_device_handle_t h = spi_dev(bus_.port, hz, mode);
  if (!h) return Err::Invalid;
  Err e = Err::Ok;
  if (cs != kNoPin) gpio_set_level(gpio_num_t(cs), 0);
  spi_transaction_t t{};
  if (duplex) {
    t.length = wn * 8; t.tx_buffer = w; t.rx_buffer = r;
    e = map(spi_device_polling_transmit(h, &t));
  } else {
    if (wn) {
      t.length = wn * 8; t.tx_buffer = w;
      e = map(spi_device_polling_transmit(h, &t));
    }
    if (e == Err::Ok && rn) {
      spi_transaction_t q{};
      q.length = rn * 8; q.rxlength = rn * 8; q.rx_buffer = r;
      e = map(spi_device_polling_transmit(h, &q));
    }
  }
  if (cs != kNoPin) gpio_set_level(gpio_num_t(cs), 1);
  return e;
}

Err Uart::begin() {
  if (bus_.port >= SOC_UART_NUM) return Err::Invalid;
  uart_port_t u = uart_port_t(bus_.port);
  if (uart_is_driver_installed(u)) return Err::Ok;
  uart_config_t c{};
  c.baud_rate = int(baud_);
  c.data_bits = UART_DATA_8_BITS;
  c.parity = UART_PARITY_DISABLE;
  c.stop_bits = UART_STOP_BITS_1;
  c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  c.source_clk = UART_SCLK_DEFAULT;
  Err e = map(uart_driver_install(u, 256, 0, 0, nullptr, 0));
  if (e == Err::Ok) e = map(uart_param_config(u, &c));
  if (e == Err::Ok) e = map(uart_set_pin(u, pin_or_none(bus_.tx), pin_or_none(bus_.rx), -1, -1));
  return e;
}
size_t Uart::write(const uint8_t* d, size_t n) {
  int k = uart_write_bytes(uart_port_t(bus_.port), d, n);
  return k < 0 ? 0 : size_t(k);
}
Err Uart::flush(uint32_t timeout_ms) {
  return uart_wait_tx_done(uart_port_t(bus_.port), pdMS_TO_TICKS(timeout_ms) + 1) == ESP_OK ? Err::Ok : Err::Timeout;
}
size_t Uart::available() {
  size_t n = 0;
  uart_get_buffered_data_len(uart_port_t(bus_.port), &n);
  return n;
}
size_t Uart::read(uint8_t* buf, size_t n, uint32_t timeout_ms) {
  int k = uart_read_bytes(uart_port_t(bus_.port), buf, n, pdMS_TO_TICKS(timeout_ms));
  return k < 0 ? 0 : size_t(k);
}

namespace detail {
void log_raw(const char* s, size_t n) { fwrite(s, 1, n, stdout); }   // Arduino layer: Serial
}  // namespace detail

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void warn(const char* f, ...) { va_list ap; va_start(ap, f); vlog("W", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); va_end(ap); for (;;) vTaskDelay(1000); }
}  // namespace log
namespace detail {
// The app runs in ESP-IDF's main task. A loop that polls vr::Every never blocks, so the idle task of that core
// never runs and the task watchdog (CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU*) reports it after 5 s, though
// nothing is stuck. Like Arduino-ESP32 on its loop core, stop watching that idle task; vr::watchdog still
// watches the app (docs/changes/0012-espidf-app-core-idle-watchdog.md).
// Reconfigured rather than esp_task_wdt_delete: the watchdog keeps its own idle mask and a later reconfigure
// (vr::watchdog) asserts on an idle task deleted behind its back.
void system_init() {
#if CONFIG_ESP_TASK_WDT_INIT
  uint32_t idle = 0;
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
  idle |= 1u << 0;
#endif
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1
  idle |= 1u << 1;
#endif
  const uint32_t without_app_core = idle & ~(1u << xPortGetCoreID());
  if (without_app_core == idle) return;
#if CONFIG_ESP_TASK_WDT_PANIC
  constexpr bool kPanic = true;
#else
  constexpr bool kPanic = false;
#endif
  const esp_task_wdt_config_t cfg = {CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000u, without_app_core, kPanic};
  esp_task_wdt_reconfigure(&cfg);
#endif
}
}  // namespace detail
}  // namespace verino
#endif
