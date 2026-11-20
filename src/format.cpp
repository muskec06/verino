// vr::format: a small printf subset without heap or newlib printf. Apache-2.0.
// Supported: %d %i %u %x %X %c %s %% and %.Nf (N <= 6, default 2, float precision), %.Ns and %.*s, with
// optional width and zero padding ("%5d", "%02x", "%08.3f"), and the length modifiers h hh l ll j z t on the
// integer conversions ("%lld" takes a 64-bit argument; without the modifier an int64_t would shift every
// argument after it). Returns the length the full
// output would have, like snprintf; the buffer is always terminated when n > 0.
// Size matters here (measured on STM32F4, see docs/STATUS.md): every conversion renders into
// one small buffer, then a single step pads and copies it.
#include "verino.h"

namespace verino {
namespace {
// Appends v in the given base to t at k (most significant digit first); returns the end index.
int put_uint(char* t, int k, uint64_t v64, unsigned base, char a) {
  char r[22];
  int m = 0;
  while (v64 >> 32) {   // 64-bit values only: the division helper is linked by the HALs anyway
    unsigned d = unsigned(v64 % base);
    r[m++] = char(d < 10 ? '0' + d : a + d - 10);
    v64 /= base;
  }
  uint32_t v = uint32_t(v64);
  do {
    unsigned d = v % base;
    r[m++] = char(d < 10 ? '0' + d : a + d - 10);
    v /= base;
  } while (v);
  while (m) t[k++] = r[--m];
  return k;
}
}  // namespace

size_t vformat(char* buf, size_t n, const char* f, va_list ap) {
  size_t i = 0;
  auto put = [&](char c) {
    if (i + 1 < n) buf[i] = c;
    ++i;
  };
  for (; *f; ++f) {
    if (*f != '%') { put(*f); continue; }
    const char* start = f++;
    bool zero = *f == '0';
    if (zero) ++f;
    int width = 0, prec = -1;
    while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
    if (*f == '.' && f[1] == '*') {   // precision from the arguments: "%.*s", len, data (not NUL-terminated)
      prec = va_arg(ap, int);
      if (prec < 0) prec = -1;
      f += 2;
    } else if (*f == '.') {
      prec = 0;
      while (*++f >= '0' && *f <= '9') prec = prec * 10 + (*f - '0');
    }
    int size = 4;   // bytes of an integer argument: int, or long / long long / size_t by modifier
    while (*f == 'h') ++f;
    if (*f == 'l' && f[1] == 'l') { size = 8; f += 2; }
    else if (*f == 'l') { size = int(sizeof(long)); ++f; }
    else if (*f == 'j') { size = 8; ++f; }
    else if (*f == 'z' || *f == 't') { size = int(sizeof(size_t)); ++f; }
    char t[24];
    const char* s = t;
    int len = 0;
    bool neg = false;
    switch (*f) {
      case 'd':
      case 'i':
      case 'u':
      case 'x':
      case 'X': {
        bool sgn = *f == 'd' || *f == 'i';
        uint64_t v;
        if (size == 8) {
          v = va_arg(ap, unsigned long long);
          if (sgn && int64_t(v) < 0) { neg = true; v = 0u - v; }
        } else {
          v = va_arg(ap, unsigned);
          if (sgn && int32_t(v) < 0) { neg = true; v = uint32_t(0u - uint32_t(v)); }  // no INT_MIN overflow
        }
        len = put_uint(t, 0, v, *f == 'x' || *f == 'X' ? 16 : 10, *f == 'X' ? 'A' : 'a');
        break;
      }
      case 'c': t[0] = char(va_arg(ap, int)); len = 1; zero = false; break;
      case 's':
        s = va_arg(ap, const char*);
        if (!s) s = "(null)";
        while ((prec < 0 || len < prec) && s[len]) ++len;   // limit first: data may end without a NUL
        zero = false;
        break;
      case 'f': {
        // Float math on purpose: STM32F4/ESP32 have a single-precision FPU, double would need
        // software emulation. About 7 significant digits.
        float v = float(va_arg(ap, double));
        if (prec < 0) prec = 2;
        if (prec > 6) prec = 6;
        neg = v < 0;
        if (neg) v = -v;
        if (!(v < 4294967040.0f)) {  // NaN, inf, or beyond 32 bits: no 64-bit math on MCUs
          s = v != v ? (neg = false, "nan") : v > 3.4e38f ? "inf" : "ovf";
          len = 3;
          zero = false;
          break;
        }
        uint32_t scale = 1;
        for (int k = 0; k < prec; ++k) scale *= 10;
        uint32_t whole = uint32_t(v);
        uint32_t frac = uint32_t((v - float(whole)) * float(scale) + 0.5f);
        if (frac >= scale) { frac -= scale; ++whole; }
        len = put_uint(t, 0, whole, 10, 'a');
        if (prec) {
          t[len++] = '.';
          for (uint32_t z = scale / 10; z > 1 && frac < z; z /= 10) t[len++] = '0';
          len = put_uint(t, len, frac, 10, 'a');
        }
        if (whole == 0 && frac == 0) neg = false;  // "-0.00" prints as "0.00"
        break;
      }
      case '%': put('%'); continue;
      default:  // unknown conversion or a lone '%' at the end: print it unchanged
        if (!*f) --f;
        for (const char* c = start; c <= f; ++c) put(*c);
        continue;
    }
    int padn = width - len - (neg ? 1 : 0);
    if (!zero) for (; padn > 0; --padn) put(' ');
    if (neg) put('-');
    for (; padn > 0; --padn) put('0');
    for (int k = 0; k < len; ++k) put(s[k]);
  }
  if (n) buf[i < n ? i : n - 1] = 0;
  return i;
}

size_t format(char* out, size_t n, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  size_t r = vformat(out, n, fmt, ap);
  va_end(ap);
  return r;
}
}  // namespace verino
