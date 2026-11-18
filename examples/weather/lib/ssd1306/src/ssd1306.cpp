#include "ssd1306.h"
#include <string.h>
#include "font5x8.h"

bool Ssd1306::begin() {
  static const uint8_t init[] = {0x00, 0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
                                 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF};
  clear();
  return dev_.write(init, sizeof init) == vr::Err::Ok;
}
void Ssd1306::clear() { memset(buf_, 0, sizeof buf_); x_ = y_ = 0; }
void Ssd1306::glyph(char c) {
  if (c == '\n') { x_ = 0; y_ += 8 * size_; return; }
  if (c < 32 || c > 126) c = '?';
  for (uint8_t col = 0; col < 5; ++col) {
    uint8_t bits = kFont5x8[c - 32][col];
    for (uint8_t row = 0; row < 8; ++row) {
      if (!(bits >> row & 1)) continue;
      for (uint8_t dx = 0; dx < size_; ++dx)
        for (uint8_t dy = 0; dy < size_; ++dy) {
          unsigned px = x_ + col * size_ + dx, py = y_ + row * size_ + dy;
          if (px < 128 && py < 64) buf_[px + (py / 8) * 128] |= uint8_t(1 << (py & 7));
        }
    }
  }
  x_ += 6 * size_;
}
void Ssd1306::print(const char* s) { while (*s) glyph(*s++); }
void Ssd1306::printf(const char* fmt, ...) {
  char t[64]; va_list ap; va_start(ap, fmt); vr::vformat(t, sizeof t, fmt, ap); va_end(ap); print(t);
}
bool Ssd1306::display() {
  static const uint8_t win[] = {0x00, 0x21, 0, 127, 0x22, 0, 7};
  if (dev_.write(win, sizeof win) != vr::Err::Ok) return false;
  uint8_t chunk[17]; chunk[0] = 0x40;
  for (size_t i = 0; i < sizeof buf_; i += 16) {
    memcpy(chunk + 1, buf_ + i, 16);
    if (dev_.write(chunk, sizeof chunk) != vr::Err::Ok) return false;
  }
  return true;
}
