#pragma once
#include <verino.h>

class Ssd1306 {
 public:
  static constexpr const char* kName = "SSD1306";
  explicit Ssd1306(vr::I2c& bus, uint8_t addr = 0x3C) : dev_(bus, addr) {}
  bool begin();
  void clear();
  void set_cursor(uint8_t x, uint8_t y) { x_ = x; y_ = y; }
  void set_text_size(uint8_t s) { size_ = s ? s : 1; }
  void print(const char* s);
  void printf(const char* fmt, ...);
  bool display();
 private:
  void glyph(char c);
  vr::I2cDevice dev_;
  uint8_t buf_[128 * 64 / 8] = {};
  uint8_t x_ = 0, y_ = 0, size_ = 1;
};
