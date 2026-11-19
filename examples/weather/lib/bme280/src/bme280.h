#pragma once
#include <verino.h>

class Bme280 {
 public:
  static constexpr const char* kName = "BME280";
  struct Measurement { float temperature_c, humidity_pct, pressure_pa; };
  explicit Bme280(vr::I2c& bus, uint8_t addr = 0x76) : dev_(bus, addr) {}
  bool begin();
  std::optional<Measurement> read();   // blocking: one I2C transaction (~0.3 ms at 400 kHz)
  bool trigger();                      // non-blocking: start one forced-mode conversion
  bool ready();                        // true when the conversion is finished
 private:
  vr::I2cDevice dev_;
  uint16_t t1_ = 0, p1_ = 0;
  int16_t t2_ = 0, t3_ = 0, p2_ = 0, p3_ = 0, p4_ = 0, p5_ = 0, p6_ = 0, p7_ = 0, p8_ = 0, p9_ = 0;
  uint8_t h1_ = 0, h3_ = 0;
  int16_t h2_ = 0, h4_ = 0, h5_ = 0;
  int8_t h6_ = 0;
};
