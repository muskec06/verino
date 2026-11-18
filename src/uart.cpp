// Uart helpers shared by every backend; the backend provides begin, write(data, n),
// available and read. Apache-2.0.
#include "verino.h"

namespace verino {

size_t Uart::write(const char* text) {
  size_t n = 0;
  while (text[n]) ++n;
  return write(reinterpret_cast<const uint8_t*>(text), n);
}

size_t Uart::print(const char* fmt, ...) {
  char buf[128];
  va_list ap;
  va_start(ap, fmt);
  size_t n = vformat(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (n > sizeof buf - 1) n = sizeof buf - 1;
  return write(reinterpret_cast<const uint8_t*>(buf), n);
}

bool Uart::read_line(char* buf, size_t n, uint32_t timeout_ms) {
  if (n == 0) return false;
  uint32_t start = millis();
  for (;;) {
    uint8_t c;
    if (read(&c, 1, 0) == 0) {
      if (timeout_ms == 0 || millis() - start >= timeout_ms) return false;
      delay_ms(1);
      continue;
    }
    if (c == '\r') continue;
    if (c == '\n') {
      buf[line_len_ < n - 1 ? line_len_ : n - 1] = 0;
      line_len_ = 0;
      return true;
    }
    if (line_len_ < n - 1) buf[line_len_] = char(c);
    if (line_len_ < 0xFFFF) ++line_len_;
  }
}

}  // namespace verino
