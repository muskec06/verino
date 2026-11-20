// Arduino Wire on a vr::I2c bus. A write ended with endTransmission(false) is held and sent together
// with the following requestFrom() as one write-then-read (repeated start), so register reads work as
// on Arduino; its NACK, if any, shows up as a short read.
#pragma once
#include "Arduino.h"

#define WIRE_HAS_END 1
#ifndef VR_ARDUINO_WIRE_BUFFER
#define VR_ARDUINO_WIRE_BUFFER 128
#endif

class TwoWire {
 public:
  explicit TwoWire(vr::I2c& bus) : bus_(&bus) {}
  void begin() {}
  void begin(uint8_t) {}
  void begin(int, int) {}            // ESP32 core: pins come from the vr::I2c bus instead
  void end() {}
  void setClock(uint32_t) {}         // the clock is the vr::I2cBus's
  void setWireTimeout(uint32_t = 25000, bool = false) {}

  void beginTransmission(uint8_t addr);
  void beginTransmission(int addr) { beginTransmission(uint8_t(addr)); }
  size_t write(uint8_t b);
  size_t write(const uint8_t* data, size_t n);
  // 0 sent, 1 too long for the buffer, 2 address NACK, 4 other error, 5 timeout.
  uint8_t endTransmission(bool stop = true);
  uint8_t endTransmission(uint8_t stop) { return endTransmission(stop != 0); }
  uint8_t endTransmission(int stop) { return endTransmission(stop != 0); }

  uint8_t requestFrom(uint8_t addr, uint8_t n, uint8_t stop = 1);
  uint8_t requestFrom(uint8_t addr, size_t n, bool stop = true) { return requestFrom(addr, uint8_t(n), uint8_t(stop)); }
  uint8_t requestFrom(int addr, int n, int stop = 1) { return requestFrom(uint8_t(addr), uint8_t(n), uint8_t(stop)); }
  int available() { return int(rx_len_ - rx_pos_); }
  int read() { return rx_pos_ < rx_len_ ? rx_[rx_pos_++] : -1; }
  int peek() { return rx_pos_ < rx_len_ ? rx_[rx_pos_] : -1; }
  void flush() {}

 private:
  uint8_t flush_held();              // sends a held write on its own

  vr::I2c* bus_;
  uint8_t addr_ = 0;
  uint8_t tx_[VR_ARDUINO_WIRE_BUFFER];
  size_t tx_len_ = 0;
  bool tx_overflow_ = false;
  bool held_ = false;                // tx_ waits for a requestFrom (endTransmission(false))
  uint8_t rx_[VR_ARDUINO_WIRE_BUFFER];
  size_t rx_len_ = 0, rx_pos_ = 0;
};
extern TwoWire Wire;

// In the app, once: makes `Wire` the given vr::I2c bus.
#define VR_ARDUINO_WIRE(bus) TwoWire Wire{bus}
