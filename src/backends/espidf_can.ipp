// vr::Can on ESP32 (verino_can.h only): ESP-IDF 6's TWAI driver (esp_driver_twai, on-chip node). Apache-2.0.
#pragma once
#include "esp_twai.h"
#include "esp_twai_onchip.h"

namespace verino {
namespace detail_twai {
inline bool on_rx(twai_node_handle_t node, const twai_rx_done_event_data_t*, void* ctx) {
  uint8_t buf[8];
  twai_frame_t f{};
  f.buffer = buf;
  f.buffer_len = sizeof buf;
  if (twai_node_receive_from_isr(node, &f) != ESP_OK) return false;
  can::Frame out;
  out.id = f.header.id;
  out.ext = f.header.ide;
  out.rtr = f.header.rtr;
  out.len = uint8_t(f.header.dlc > 8 ? 8 : f.header.dlc);
  for (uint8_t i = 0; i < out.len && !out.rtr; ++i) out.data[i] = buf[i];
  Can* c = static_cast<Can*>(ctx);
  if (c->accepts(out)) c->push(out);
  return false;
}
inline twai_node_handle_t node(void* impl) { return static_cast<twai_node_handle_t>(impl); }
inline Err apply_filter(twai_node_handle_t n, uint32_t id, uint32_t mask, bool ext) {
  twai_mask_filter_config_t m{};
  m.id = id;
  m.mask = mask;
  m.is_ext = ext;
  return twai_node_config_mask_filter(n, 0, &m) == ESP_OK ? Err::Ok : Err::Invalid;
}
}  // namespace detail_twai

inline Err Can::begin() {
  if (started_) return Err::Ok;
  twai_onchip_node_config_t cfg{};
  cfg.io_cfg.tx = gpio_num_t(bus_.tx);
  cfg.io_cfg.rx = gpio_num_t(bus_.rx);
  cfg.io_cfg.quanta_clk_out = GPIO_NUM_NC;
  cfg.io_cfg.bus_off_indicator = GPIO_NUM_NC;
  cfg.bit_timing.bitrate = bitrate_;
  cfg.fail_retry_cnt = -1;   // CAN repeats a frame until it is acknowledged; send() bounds the wait
  cfg.tx_queue_depth = 4;
  twai_node_handle_t n = nullptr;
  if (twai_new_node_onchip(&cfg, &n) != ESP_OK) return Err::Invalid;
  twai_event_callbacks_t cbs{};
  cbs.on_rx_done = &detail_twai::on_rx;
  if (twai_node_register_event_callbacks(n, &cbs, this) != ESP_OK) return Err::Invalid;
  if (acc_mask_ && detail_twai::apply_filter(n, acc_id_, acc_mask_, acc_ext_) != Err::Ok) return Err::Invalid;
  if (twai_node_enable(n) != ESP_OK) return Err::Invalid;
  impl_ = n;
  started_ = true;
  return Err::Ok;
}

inline Err Can::send(const can::Frame& f, uint32_t timeout_ms) {
  if (!started_) return Err::Invalid;
  if (f.len > 8 || f.id > (f.ext ? 0x1FFFFFFFu : 0x7FFu)) return Err::Invalid;
  if (state() == can::State::BusOff) return Err::Busy;
  uint8_t buf[8];
  for (uint8_t i = 0; i < 8; ++i) buf[i] = f.data[i];
  twai_frame_t t{};
  t.header.id = f.id;
  t.header.dlc = f.len;
  t.header.ide = f.ext;
  t.header.rtr = f.rtr;
  t.buffer = buf;
  t.buffer_len = f.rtr ? 0 : f.len;
  twai_node_handle_t n = detail_twai::node(impl_);
  if (twai_node_transmit(n, &t, int(timeout_ms)) != ESP_OK) return Err::Timeout;
  // buf lives on this stack: wait until the driver has sent it (acknowledged), or give up
  return twai_node_transmit_wait_all_done(n, int(timeout_ms)) == ESP_OK ? Err::Ok : Err::Timeout;
}

inline Err Can::accept(uint32_t id, uint32_t mask, bool ext) {
  acc_id_ = id;
  acc_mask_ = mask;
  acc_ext_ = ext;
  if (!started_) return Err::Ok;
  twai_node_handle_t n = detail_twai::node(impl_);
  twai_node_disable(n);
  Err e = detail_twai::apply_filter(n, id, mask, ext);
  twai_node_enable(n);
  return e;
}

inline can::State Can::state() {
  if (!started_) return can::State::Stopped;
  twai_node_status_t st{};
  if (twai_node_get_info(detail_twai::node(impl_), &st, nullptr) != ESP_OK) return can::State::Stopped;
  switch (st.state) {
    case TWAI_ERROR_ACTIVE: return can::State::Active;
    case TWAI_ERROR_WARNING: return can::State::Warning;
    case TWAI_ERROR_PASSIVE: return can::State::Passive;
    default: return can::State::BusOff;
  }
}

inline Err Can::recover() {
  if (!started_) return Err::Invalid;
  return twai_node_recover(detail_twai::node(impl_)) == ESP_OK ? Err::Ok : Err::Busy;
}
}  // namespace verino
