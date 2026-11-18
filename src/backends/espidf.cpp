#if defined(ESP_PLATFORM)
#include "verino.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "rom/ets_sys.h"

namespace verino {
namespace {
i2c_master_bus_handle_t g_bus;
struct Dev { uint8_t addr; i2c_master_dev_handle_t h; };
Dev g_dev[8];
uint8_t g_ndev = 0;
uint32_t g_hz = 400000;
uint32_t g_out = 0;  // output latch for toggle()

i2c_master_dev_handle_t dev(uint8_t addr) {
  for (uint8_t i = 0; i < g_ndev; ++i) if (g_dev[i].addr == addr) return g_dev[i].h;
  if (g_ndev == 8) return nullptr;
  i2c_device_config_t c{}; c.dev_addr_length = I2C_ADDR_BIT_LEN_7; c.device_address = addr; c.scl_speed_hz = g_hz;
  i2c_master_dev_handle_t h; if (i2c_master_bus_add_device(g_bus, &c, &h) != ESP_OK) return nullptr;
  g_dev[g_ndev++] = {addr, h};
  return h;
}
Err map(esp_err_t e) { return e == ESP_OK ? Err::Ok : e == ESP_ERR_TIMEOUT ? Err::Timeout : Err::Nack; }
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
void delay_ms(uint32_t ms) { vTaskDelay(ms >= portTICK_PERIOD_MS ? pdMS_TO_TICKS(ms) : 1); }
void delay_us(uint32_t us) { ets_delay_us(us); }

bool Pin::begin() {
  gpio_config_t c{}; c.pin_bit_mask = 1ull << id_;
  c.mode = mode_ == Output ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT;
  c.pull_up_en = mode_ == InputPullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
  c.pull_down_en = mode_ == InputPulldown ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
  return gpio_config(&c) == ESP_OK;
}
void Pin::high() { g_out |= 1u << (id_ & 31); gpio_set_level(gpio_num_t(id_), 1); }
void Pin::low() { g_out &= ~(1u << (id_ & 31)); gpio_set_level(gpio_num_t(id_), 0); }
void Pin::toggle() { (g_out >> (id_ & 31) & 1) ? low() : high(); }
bool Pin::read() const { return gpio_get_level(gpio_num_t(id_)); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) {
  static bool service = false;
  if (!service) { gpio_install_isr_service(0); service = true; }
  gpio_set_intr_type(gpio_num_t(id_), edge ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE);
  gpio_isr_handler_add(gpio_num_t(id_), cb, ctx);
}

Err I2c::begin() {
  g_hz = hz_;
  i2c_master_bus_config_t c{}; c.i2c_port = I2C_NUM_0; c.sda_io_num = GPIO_NUM_21; c.scl_io_num = GPIO_NUM_22;
  c.clk_source = I2C_CLK_SRC_DEFAULT; c.glitch_ignore_cnt = 7; c.flags.enable_internal_pullup = true;
  return map(i2c_new_master_bus(&c, &g_bus));
}
Err I2c::write(uint8_t addr, const uint8_t* d, size_t n) {
  auto h = dev(addr); if (!h) return Err::Invalid;
  return map(i2c_master_transmit(h, d, n, 50));
}
Err I2c::write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  auto h = dev(addr); if (!h) return Err::Invalid;
  return map(i2c_master_transmit_receive(h, w, wn, r, rn, 50));
}

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); va_end(ap); for (;;) vTaskDelay(1000); }
}  // namespace log
namespace detail { void system_init() {} }
}  // namespace verino
#endif
