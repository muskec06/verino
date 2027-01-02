// Verino CAN bus (opt-in: #include <verino_can.h>). Apache-2.0.
//
//   vr::Can can{pins::CAN, 500000};                       // started by VR_APP, like vr::Uart
//   vr::can::Frame f{0x123, 2, {0x01, 0x02}};             // id, length, data (standard 11-bit id)
//   if (can.send(f) != vr::Err::Ok) ...                   // Ok once the frame is on the bus (acknowledged)
//   vr::can::Frame in;
//   if (can.receive(in, 100)) vr::log::info("id %x len %u", unsigned(in.id), unsigned(in.len));
//
// Classic CAN 2.0A/B: 11- or 29-bit ids, 0..8 data bytes, remote frames. A transceiver (SN65HVD230, TJA1050,
// MCP2551...) sits between the pins and the bus, and the bus needs its two 120 ohm terminations and at least one
// other node: without an acknowledgement a frame is repeated until send() times out.
// accept(id, mask): only frames with (frame.id & mask) == (id & mask) are received; call it before begin()
// returns (at file scope: right after the object) or any time later. Received frames wait in a queue of 32;
// later ones are dropped (dropped() counts them).
// ESP32: the TWAI controller through ESP-IDF's driver (esp_driver_twai), port 0, any pins through the GPIO
//   matrix; bit rates 25 k..1 M. STM32: bxCAN1 (and CAN2 on parts that have it) on the chip's CAN pins; F4 parts
//   with CAN (F405/407/446...), not the F411 (it has none). STM32G4: FDCAN1 to FDCAN3 with classic frames; STM32H7: FDCAN1 and FDCAN2, the same. Native: frames go to native::can_take and come
//   from native::can_feed. i.MX RT: FlexCAN1 and FlexCAN2 (a standard and an extended receive mailbox, so a burst
//   faster than the interrupt can overrun a mailbox; no Rx FIFO yet).
// Header-only on hardware, like verino_sleep.h: only programs that include it link the CAN code.
#pragma once
#include "verino.h"
#include <initializer_list>

namespace verino {
namespace can {
struct Frame {
  uint32_t id = 0;
  uint8_t len = 0;          // 0..8
  uint8_t data[8] = {};
  bool ext = false;         // 29-bit id
  bool rtr = false;         // remote frame (no data, len = requested length)
  Frame() = default;
  Frame(uint32_t id_, uint8_t len_, std::initializer_list<uint8_t> bytes = {}, bool ext_ = false)
      : id(id_), len(len_ > 8 ? 8 : len_), ext(ext_) {
    uint8_t i = 0;
    for (uint8_t b : bytes)
      if (i < 8) data[i++] = b;
  }
};
enum class State : uint8_t { Stopped, Active, Warning, Passive, BusOff };   // error states of CAN 2.0
constexpr size_t kRxQueue = 32;
}  // namespace can

class Can {
 public:
  Can(const CanBus& bus, uint32_t bitrate) : bus_(bus), bitrate_(bitrate), reg_(&thunk, this) {}
  Can(const Can&) = delete;
  Can& operator=(const Can&) = delete;
  Err begin();
  // Waits up to timeout_ms for the frame to be sent and acknowledged. Err::Timeout: no other node answered
  // (or the bus is busy); Err::Busy: bus-off (recover() first); Err::Invalid: length > 8 or id too large.
  Err send(const can::Frame& f, uint32_t timeout_ms = 50);
  bool receive(can::Frame& f, uint32_t timeout_ms = 0);
  size_t available();
  Err accept(uint32_t id, uint32_t mask, bool ext = false);
  can::State state();
  Err recover();              // leave bus-off (CAN's 128 x 11 recessive bits, then active again)
  uint32_t dropped() const { return dropped_; }
  uint32_t bitrate() const { return bitrate_; }

  // Backend use (receive path): put a frame in the queue (false when full); the acceptance filter.
  bool push(const can::Frame& f);
  bool accepts(const can::Frame& f) const {
    return acc_mask_ == 0 || (f.ext == acc_ext_ && (f.id & acc_mask_) == (acc_id_ & acc_mask_));
  }

 private:
  static bool thunk(void* p) { return static_cast<Can*>(p)->begin() == Err::Ok; }
  CanBus bus_;
  uint32_t bitrate_;
  uint32_t acc_id_ = 0, acc_mask_ = 0;
  bool acc_ext_ = false;
  bool started_ = false;
  volatile uint16_t head_ = 0, tail_ = 0;   // queue: written by the receive interrupt, read by the app
  can::Frame q_[can::kRxQueue];
  volatile uint32_t dropped_ = 0;
  void* impl_ = nullptr;
  detail::AutoBegin reg_;
};

inline bool Can::push(const can::Frame& f) {
  const uint16_t next = uint16_t((head_ + 1) % can::kRxQueue);
  if (next == tail_) {
    dropped_ = dropped_ + 1;
    return false;
  }
  q_[head_] = f;
  __atomic_thread_fence(__ATOMIC_RELEASE);   // the frame before the index (receive interrupt on another core)
  head_ = next;
  return true;
}
inline size_t Can::available() { return (head_ + can::kRxQueue - tail_) % can::kRxQueue; }
inline bool Can::receive(can::Frame& f, uint32_t timeout_ms) {
  for (uint32_t t = millis();;) {
    if (tail_ != head_) {
      __atomic_thread_fence(__ATOMIC_ACQUIRE);
      f = q_[tail_];
      tail_ = uint16_t((tail_ + 1) % can::kRxQueue);
      return true;
    }
    if (millis() - t >= timeout_ms) return false;
    delay_ms(1);
  }
}

}  // namespace verino

#if defined(ESP_PLATFORM)
#include "backends/espidf_can.ipp"
#elif defined(VR_BACKEND_NUMICRO)
#error "vr::Can: the M031 and M032 have no CAN controller"
#elif defined(VR_BACKEND_SAMD21)
#error "vr::Can: the SAM D21 has no CAN controller"
#elif defined(VR_BACKEND_NRF52)
#error "vr::Can: the nRF52 has no CAN controller"
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC) || defined(VR_BACKEND_MCUX)
// STM32: Can's members are in backends/stm32cube.cpp (stand-alone); CubeMX mode does not have vr::Can yet.
// i.MX RT: backends/mcuxpresso.cpp (FlexCAN1 and FlexCAN2, polled transmit, interrupt receive).
#else
namespace verino::native {
// The simulated bus behind vr::Can: frames the program sent, oldest first (false when none); frames other nodes
// send (into every started Can on that port, through its acceptance filter); a hook called on every send (it
// may answer with can_feed); send() fails with Err::Timeout while can_ack(port, false) (no node acknowledges).
bool can_take(uint8_t port, can::Frame& f);
void can_feed(uint8_t port, const can::Frame& f);
using CanSendHook = void (*)(void* ctx, const can::Frame& f);
void can_on_send(uint8_t port, CanSendHook fn, void* ctx = nullptr);
void can_ack(uint8_t port, bool ack);
}  // namespace verino::native
#endif
