// VR_I2C_TRACE: every I2C transaction as a replay-script line (the grammar of src/verino_native.h),
// so a run on the board becomes a native test. Off by default: build with -DVR_I2C_TRACE.
#include "verino.h"

#ifdef VR_I2C_TRACE
namespace verino {

namespace {
const char* err_word(Err e) {
  switch (e) {
    case Err::Nack: return "nack";
    case Err::Timeout: return "timeout";
    default: return "busy";
  }
}

void put_hex(char* line, size_t& n, size_t cap, uint8_t b) {
  static const char kHex[] = "0123456789ABCDEF";
  if (n + 3 >= cap) return;
  line[n++] = ' ';
  line[n++] = kHex[b >> 4];
  line[n++] = kHex[b & 0x0F];
}
}  // namespace

// "W 76 F4 27", "R 76 D0 > 60", "R 38 > 1C 66 ..." (read without a register address),
// "R 76 D0 > ?1 = nack" (the data did not arrive). Lines longer than a log line are cut into
// "VR_I2C" + "VR_I2C+" pieces of whole bytes; tools/hwcheck.py joins them.
Err I2c::traced(uint8_t addr, const uint8_t* w, size_t wn, const uint8_t* r, size_t rn, Err e) {
  char line[400];
  size_t n = 0;
  line[n++] = rn ? 'R' : 'W';
  put_hex(line, n, sizeof line, addr);
  for (size_t i = 0; i < wn; ++i) put_hex(line, n, sizeof line, w[i]);
  if (rn) {
    line[n++] = ' ';
    line[n++] = '>';
    if (e == Err::Ok) {
      for (size_t i = 0; i < rn; ++i) put_hex(line, n, sizeof line, r[i]);
    } else {
      n += format(line + n, sizeof line - n, " ?%u", unsigned(rn));
    }
  }
  if (e != Err::Ok) n += format(line + n, sizeof line - n, " = %s", err_word(e));
  line[n < sizeof line ? n : sizeof line - 1] = 0;
  // A log line holds ~115 characters after its prefix: cut at a space before 96 characters.
  const char* p = line;
  bool first = true;
  while (*p) {
    size_t len = 0, cut = 0;
    while (p[len] && len < 96) { if (p[len] == ' ') cut = len; ++len; }
    if (!p[len]) cut = len;
    else if (cut == 0) cut = len;
    char piece[100];
    for (size_t i = 0; i < cut; ++i) piece[i] = p[i];
    piece[cut] = 0;
    log::info("%s %s", first ? "VR_I2C" : "VR_I2C+", piece);
    p += cut;
    while (*p == ' ') ++p;
    first = false;
  }
  return e;
}

}  // namespace verino
#endif
