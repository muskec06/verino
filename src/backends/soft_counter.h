// vr::Counter and vr::Encoder in software on GPIO edge interrupts, for chips whose hardware Verino does not count with (ESP32-C3: no PCNT;
// i.MX RT: the QTimer is not used yet). A pulse train faster than the interrupts can follow loses counts, unlike the hardware counters.
// Internal to the backends. Apache-2.0.
#pragma once
#include "verino.h"

namespace verino::soft {
// From the backend: the pin's level (called in the interrupt), the pin as an input with a pull-up, and an interrupt on its edges
// (0 falling, 1 rising, 2 both).
bool level(PinId id);
Err input(PinId id);
void on_edge(PinId id, void (*cb)(void*), void* ctx, uint8_t edge);

struct CounterSlot {
  PinId pin;
  volatile uint32_t n;
};
struct EncoderSlot {
  PinId a, b;
  uint8_t state;
  volatile int32_t pos;
};
inline CounterSlot g_counter[4];
inline EncoderSlot g_encoder[2];
inline uint8_t g_counter_n = 0, g_encoder_n = 0;

inline void counter_isr(void* ctx) {
  CounterSlot* c = static_cast<CounterSlot*>(ctx);
  c->n = c->n + 1;
}
inline void encoder_isr(void* ctx) {
  EncoderSlot* e = static_cast<EncoderSlot*>(ctx);
  const uint8_t now = uint8_t((level(e->a) << 1) | level(e->b));
  // 2-bit Gray code: A falling first (3 -> 1 -> 0 -> 2 -> 3) counts up, the other way down
  static constexpr int8_t kStep[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  e->pos = e->pos + kStep[(e->state << 2) | now];
  e->state = now;
}
}  // namespace verino::soft

namespace verino {
Err Counter::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (soft::g_counter_n >= 4) {
    log::error("Counter: all 4 software counters are in use");
    return Err::Busy;
  }
  if (Err e = soft::input(pin_); e != Err::Ok) return e;
  unit_ = soft::g_counter_n++;
  soft::g_counter[unit_].pin = pin_;
  soft::g_counter[unit_].n = 0;
  soft::on_edge(pin_, soft::counter_isr, &soft::g_counter[unit_], edge_ == Edge::Rising ? 1 : edge_ == Edge::Falling ? 0 : 2);
  return Err::Ok;
}
uint32_t Counter::count() { return unit_ == 0xFF ? 0 : soft::g_counter[unit_].n; }
void Counter::reset() {
  if (unit_ != 0xFF) soft::g_counter[unit_].n = 0;
}

Err Encoder::begin() {
  if (unit_ != 0xFF) return Err::Ok;
  if (soft::g_encoder_n >= 2) {
    log::error("Encoder: both software encoders are in use");
    return Err::Busy;
  }
  if (Err e = soft::input(a_); e != Err::Ok) return e;
  if (Err e = soft::input(b_); e != Err::Ok) return e;
  unit_ = soft::g_encoder_n++;
  soft::EncoderSlot& s = soft::g_encoder[unit_];
  s.a = a_;
  s.b = b_;
  s.state = uint8_t((soft::level(a_) << 1) | soft::level(b_));
  s.pos = 0;
  soft::on_edge(a_, soft::encoder_isr, &s, 2);
  soft::on_edge(b_, soft::encoder_isr, &s, 2);
  return Err::Ok;
}
int32_t Encoder::position() { return unit_ == 0xFF ? 0 : soft::g_encoder[unit_].pos; }
void Encoder::reset() {
  if (unit_ != 0xFF) soft::g_encoder[unit_].pos = 0;
}
}  // namespace verino
