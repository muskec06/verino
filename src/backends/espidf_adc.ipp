// vr::AnalogIn and vr::AnalogStream on the ESP32 family (ESP-IDF's adc_oneshot, adc_cali and adc_continuous drivers). Apache-2.0.
// Inline, included by verino.h, and not in espidf.cpp: a call to the driver in an object file brings esp_adc into every program, used or not, and
// with it ESP-IDF's constructor that calibrates the ADC before main() (all chips but the ESP32 and S2). It waits for the ADC without a limit.
#pragma once
#include <string.h>
#include "soc/soc_caps.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#if SOC_ADC_DMA_SUPPORTED
#include "esp_adc/adc_continuous.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#endif

namespace verino {
// ADC: one one-shot unit handle and one calibration per ADC unit, shared by every AnalogIn on it.
// 12 dB attenuation (about 0..3100 mV); results scaled to 12 bit on chips with a wider ADC.
namespace detail_adc {
struct AdcUnit {
  adc_oneshot_unit_handle_t h = nullptr;
  adc_cali_handle_t cali = nullptr;
  bool cali_tried = false;
};
inline AdcUnit g_adc[SOC_ADC_PERIPH_NUM];
inline bool g_adc1_streaming = false;   // an AnalogStream owns ADC1
inline constexpr adc_atten_t kAtten = ADC_ATTEN_DB_12;
inline constexpr int kShift = SOC_ADC_RTC_MAX_BITWIDTH > 12 ? SOC_ADC_RTC_MAX_BITWIDTH - 12 : 0;

inline void adc_calibrate(AdcUnit& u, adc_unit_t unit, adc_channel_t ch) {
  u.cali_tried = true;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
  adc_cali_curve_fitting_config_t c{};
  c.unit_id = unit;
  c.chan = ch;
  c.atten = kAtten;
  c.bitwidth = ADC_BITWIDTH_DEFAULT;
  if (adc_cali_create_scheme_curve_fitting(&c, &u.cali) != ESP_OK) u.cali = nullptr;
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
  (void)ch;
  adc_cali_line_fitting_config_t c{};
  c.unit_id = unit;
  c.atten = kAtten;
  c.bitwidth = ADC_BITWIDTH_DEFAULT;
  if (adc_cali_create_scheme_line_fitting(&c, &u.cali) != ESP_OK) u.cali = nullptr;
#else
  (void)unit; (void)ch;
#endif
  if (!u.cali) log::info("ADC%u: no eFuse calibration, read_mv() uses the nominal range", unsigned(unit) + 1);
}
}  // namespace detail_adc

inline Err AnalogIn::begin() {
  using namespace detail_adc;
  adc_unit_t unit;
  adc_channel_t ch;
  if (adc_oneshot_io_to_channel(pin_, &unit, &ch) != ESP_OK) {
    log::error("GPIO%u has no ADC input", unsigned(pin_));
    return Err::Invalid;
  }
  AdcUnit& u = g_adc[unit];
  if (unit == ADC_UNIT_1 && g_adc1_streaming) {
    log::error("GPIO%u: ADC1 is taken by an AnalogStream", unsigned(pin_));
    return Err::Busy;
  }
  if (!u.h) {
    adc_oneshot_unit_init_cfg_t cfg{};
    cfg.unit_id = unit;
    cfg.ulp_mode = ADC_ULP_MODE_DISABLE;
    if (adc_oneshot_new_unit(&cfg, &u.h) != ESP_OK) return Err::Busy;
  }
  adc_oneshot_chan_cfg_t cc{};
  cc.atten = kAtten;
  cc.bitwidth = ADC_BITWIDTH_DEFAULT;
  if (adc_oneshot_config_channel(u.h, ch, &cc) != ESP_OK) return Err::Invalid;
  if (!u.cali_tried) adc_calibrate(u, unit, ch);
  unit_ = uint8_t(unit);
  channel_ = uint8_t(ch);
  return Err::Ok;
}

namespace detail_adc {
// ESP_ERR_TIMEOUT: ADC2 is held by Wi-Fi (ESP32) -- not an error of the program.
inline bool adc_read(uint8_t unit, uint8_t ch, int& raw) {
  if (ch == 0xFF || !g_adc[unit].h) return false;
  return adc_oneshot_read(g_adc[unit].h, adc_channel_t(ch), &raw) == ESP_OK;
}
}  // namespace detail_adc

inline std::optional<uint16_t> AnalogIn::read_raw() {
  using namespace detail_adc;
  int raw = 0;
  if (!adc_read(unit_, channel_, raw)) return std::nullopt;
  return uint16_t(raw >> kShift);
}

inline std::optional<uint16_t> AnalogIn::read_mv() {
  using namespace detail_adc;
  int raw = 0;
  if (!adc_read(unit_, channel_, raw)) return std::nullopt;
  int mv = 0;
  if (g_adc[unit_].cali && adc_cali_raw_to_voltage(g_adc[unit_].cali, raw, &mv) == ESP_OK) return uint16_t(mv);
  return uint16_t(((raw >> kShift) * 3100 + 2047) / 4095);   // nominal 12 dB range, uncalibrated
}

// AnalogStream on adc_continuous (ADC1, one channel). The driver's DMA fills its pool; available()
// and read() move what has come into our ring of 12-bit samples (the oldest go when it is full).
#ifndef VR_ANALOG_STREAM_SAMPLES
#define VR_ANALOG_STREAM_SAMPLES 256
#endif
#if SOC_ADC_DMA_SUPPORTED
namespace detail_adc {
struct StreamState {
  adc_continuous_handle_t h = nullptr;
  adc_cali_handle_t cali = nullptr;
  uint16_t ring[VR_ANALOG_STREAM_SAMPLES] = {};   // {}: constant init (no constructor run), dropped when unused
  uint16_t head = 0, count = 0;
};
inline StreamState g_stream;

inline void stream_pull() {
  StreamState& s = g_stream;
  static uint8_t raw[64 * SOC_ADC_DIGI_RESULT_BYTES];
  static adc_continuous_data_t parsed[64];
  uint32_t got = 0;
  while (s.h && adc_continuous_read(s.h, raw, sizeof raw, &got, 0) == ESP_OK && got) {
    uint32_t n = 0;
    if (adc_continuous_parse_data(s.h, raw, got, parsed, &n) != ESP_OK) break;
    for (uint32_t i = 0; i < n; ++i) {
      if (!parsed[i].valid) continue;
      s.ring[s.head] = uint16_t(parsed[i].raw_data);
      s.head = uint16_t((s.head + 1) % VR_ANALOG_STREAM_SAMPLES);
      if (s.count < VR_ANALOG_STREAM_SAMPLES) ++s.count;   // full: the oldest is overwritten
    }
  }
}

// adc_continuous_start() keeps ESP-IDF's ADC lock, a mutex, while the stream runs. FreeRTOS takes an inherited priority back only when a
// task holds no mutex any more, so an application task that owned this one stayed at priority 20 after a Wi-Fi event had waited for it
// once, and tasks between the two starved. ESP-IDF's timer task owns it instead: it lives as long as the program, at a priority above.
inline esp_err_t stream_start(adc_continuous_handle_t h) {
  if (strcmp(pcTaskGetName(nullptr), "esp_timer") == 0) return adc_continuous_start(h);
  struct Job { adc_continuous_handle_t h; esp_err_t e; SemaphoreHandle_t done; };
  static Job job;                 // static: a late start after the time limit still finds them
  static StaticSemaphore_t mem;
  if (!job.done) job.done = xSemaphoreCreateBinaryStatic(&mem);
  xSemaphoreTake(job.done, 0);
  job.h = h;
  job.e = ESP_ERR_TIMEOUT;
  esp_timer_create_args_t a{};
  a.callback = [](void*) { job.e = adc_continuous_start(job.h); xSemaphoreGive(job.done); };
  a.name = "adc start";
  esp_timer_handle_t t = nullptr;
  if (esp_err_t e = esp_timer_create(&a, &t); e != ESP_OK) return e;
  esp_err_t e = esp_timer_start_once(t, 0);
  if (e == ESP_OK) e = xSemaphoreTake(job.done, pdMS_TO_TICKS(1000)) == pdTRUE ? job.e : ESP_ERR_TIMEOUT;
  esp_timer_delete(t);
  return e;
}
}  // namespace detail_adc

inline Err AnalogStream::begin() {
  using namespace detail_adc;
  if (channel_ != 0xFF) return Err::Ok;
  if (hz_ < SOC_ADC_SAMPLE_FREQ_THRES_LOW || hz_ > SOC_ADC_SAMPLE_FREQ_THRES_HIGH) {
    log::error("AnalogStream: %u Hz is outside %u .. %u Hz on this chip", unsigned(hz_),
               unsigned(SOC_ADC_SAMPLE_FREQ_THRES_LOW), unsigned(SOC_ADC_SAMPLE_FREQ_THRES_HIGH));
    return Err::Invalid;
  }
  adc_unit_t unit;
  adc_channel_t ch;
  if (adc_continuous_io_to_channel(pin_, &unit, &ch) != ESP_OK || unit != ADC_UNIT_1) {
    log::error("GPIO%u: AnalogStream needs an ADC1 pin", unsigned(pin_));
    return Err::Invalid;
  }
  if (g_stream.h || g_adc[ADC_UNIT_1].h) {
    log::error("AnalogStream: ADC1 is in use (another stream or an AnalogIn)");
    return Err::Busy;
  }
  adc_continuous_handle_cfg_t hc{};
  // the driver keeps what comes between two reads: as much as verino.h promises, not less than four frames
  constexpr uint32_t kKeep = VR_ANALOG_STREAM_SAMPLES > 4 * 64 ? VR_ANALOG_STREAM_SAMPLES : 4 * 64;
  hc.max_store_buf_size = kKeep * SOC_ADC_DIGI_RESULT_BYTES;
  hc.conv_frame_size = 64 * SOC_ADC_DIGI_RESULT_BYTES;
  hc.flags.flush_pool = 1;
  if (adc_continuous_new_handle(&hc, &g_stream.h) != ESP_OK) return Err::Busy;
  adc_digi_pattern_config_t p{};
  p.atten = kAtten;
  p.channel = uint8_t(ch);
  p.unit = ADC_UNIT_1;
  p.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;
  adc_continuous_config_t c{};
  c.pattern_num = 1;
  c.adc_pattern = &p;
  c.sample_freq_hz = hz_;
  c.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  if (adc_continuous_config(g_stream.h, &c) != ESP_OK || stream_start(g_stream.h) != ESP_OK) {
    adc_continuous_deinit(g_stream.h);
    g_stream.h = nullptr;
    return Err::Invalid;
  }
  AdcUnit cal;
  adc_calibrate(cal, ADC_UNIT_1, ch);
  g_stream.cali = cal.cali;
  g_adc1_streaming = true;
  channel_ = uint8_t(ch);
  return Err::Ok;
}
inline size_t AnalogStream::available() {
  using namespace detail_adc;
  stream_pull();
  return g_stream.count;
}
inline size_t AnalogStream::read(uint16_t* raw, size_t n) {
  using namespace detail_adc;
  stream_pull();
  StreamState& s = g_stream;
  size_t k = 0;
  for (; k < n && s.count; ++k, --s.count)
    raw[k] = s.ring[(s.head + VR_ANALOG_STREAM_SAMPLES - s.count) % VR_ANALOG_STREAM_SAMPLES];
  return k;
}
inline uint16_t AnalogStream::to_mv(uint16_t raw) const {
  using namespace detail_adc;
  int mv = 0;
  if (g_stream.cali && adc_cali_raw_to_voltage(g_stream.cali, raw, &mv) == ESP_OK) return uint16_t(mv);
  return uint16_t((uint32_t(raw) * 3100u + 2047u) / 4095u);   // nominal 12 dB range
}
#else
inline Err AnalogStream::begin() { log::error("AnalogStream: this chip has no ADC DMA"); return Err::Invalid; }
inline size_t AnalogStream::available() { return 0; }
inline size_t AnalogStream::read(uint16_t*, size_t) { return 0; }
inline uint16_t AnalogStream::to_mv(uint16_t) const { return 0; }
#endif
}  // namespace verino
