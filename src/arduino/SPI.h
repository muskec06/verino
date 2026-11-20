// Arduino SPI on a vr::Spi bus. The library drives chip select itself (digitalWrite), so transfers
// leave CS alone; the clock and mode of beginTransaction() apply until endTransaction(). LSBFIRST is
// done by reversing the bits in software.
#pragma once
#include "Arduino.h"

#define SPI_MODE0 0x00
#define SPI_MODE1 0x01
#define SPI_MODE2 0x02
#define SPI_MODE3 0x03
#define SPI_HAS_TRANSACTION 1

class SPISettings {
 public:
  SPISettings(uint32_t clock = 4000000, uint8_t bit_order = MSBFIRST, uint8_t data_mode = SPI_MODE0)
      : clock_(clock), order_(bit_order), mode_(data_mode) {}
  uint32_t clock_;
  uint8_t order_, mode_;
};

class SPIClass {
 public:
  explicit SPIClass(vr::Spi& bus) : bus_(&bus) {}
  void begin() {}
  void begin(int, int, int, int) {}  // ESP32 core: pins come from the vr::Spi bus instead
  void end() {}
  void beginTransaction(SPISettings s) { set_ = s; }
  void endTransaction() {}
  void setBitOrder(uint8_t order) { set_.order_ = order; }
  void setDataMode(uint8_t mode) { set_.mode_ = mode; }
  void setFrequency(uint32_t hz) { set_.clock_ = hz; }

  uint8_t transfer(uint8_t b);
  uint16_t transfer16(uint16_t v);
  void transfer(void* buf, size_t n);                              // in place
  void transferBytes(const uint8_t* w, uint8_t* r, uint32_t n);    // ESP32 core
  void writeBytes(const uint8_t* w, uint32_t n) { transferBytes(w, nullptr, n); }

 private:
  vr::Spi* bus_;
  SPISettings set_;
};
extern SPIClass SPI;

// In the app, once: makes `SPI` the given vr::Spi bus.
#define VR_ARDUINO_SPI(bus) SPIClass SPI{bus}
