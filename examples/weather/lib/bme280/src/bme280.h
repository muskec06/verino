#pragma once
#include <verino.h>

class Bme280 {
 public:
  static constexpr const char* kName = "BME280";
  struct Measurement { float temperature_c, humidity_pct, pressure_pa; };
  Bme280(vr::I2c& bus, uint8_t addr = 0x76) : dev_(bus, addr) {}
  bool begin();
  std::optional<Measurement> read();   // blocking: one I2C transaction (~0.3 ms at 400 kHz)
  bool trigger();                      // non-blocking: start one forced-mode conversion
  bool ready();                        // true when the conversion is finished
 private:
  vr::I2cDevice dev_;
  uint16_t t1_, p1_; int16_t t2_, t3_, p2_, p3_, p4_, p5_, p6_, p7_, p8_, p9_;
  uint8_t h1_, h3_; int16_t h2_, h4_, h5_; int8_t h6_;
};
