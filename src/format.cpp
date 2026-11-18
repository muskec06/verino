#include "verino.h"
namespace verino {
namespace {
struct Out {
  char* p; size_t n, i;
  void put(char c) { if (i + 1 < n) p[i] = c; ++i; }
  void str(const char* s) { while (*s) put(*s++); }
  void uint(uint32_t v, unsigned base) {
    char t[11]; int k = 0;
    do { unsigned d = v % base; t[k++] = char(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
    while (k) put(t[--k]);
  }
};
}  // namespace
size_t vformat(char* buf, size_t n, const char* f, va_list ap) {
  Out o{buf, n, 0};
  for (; *f; ++f) {
    if (*f != '%') { o.put(*f); continue; }
    int prec = -1;
    if (*++f == '.') { prec = 0; while (*++f >= '0' && *f <= '9') prec = prec * 10 + (*f - '0'); }
    switch (*f) {
      case 'd': case 'i': { int32_t v = va_arg(ap, int); if (v < 0) { o.put('-'); v = -v; } o.uint(uint32_t(v), 10); break; }
      case 'u': o.uint(va_arg(ap, unsigned), 10); break;
      case 'x': o.uint(va_arg(ap, unsigned), 16); break;
      case 'c': o.put(char(va_arg(ap, int))); break;
      case 's': o.str(va_arg(ap, const char*)); break;
      case 'f': {
        float v = float(va_arg(ap, double));
        if (prec < 0) prec = 2;
        if (prec > 6) prec = 6;
        if (v < 0) { o.put('-'); v = -v; }
        uint32_t scale = 1; for (int k = 0; k < prec; ++k) scale *= 10;
        uint32_t whole = uint32_t(v), frac = uint32_t((v - float(whole)) * float(scale) + 0.5f);
        if (frac >= scale) { ++whole; frac -= scale; }
        o.uint(whole, 10);
        if (prec) { o.put('.'); for (uint32_t s = scale / 10; s > 1 && frac < s; s /= 10) o.put('0'); o.uint(frac, 10); }
        break;
      }
      case '%': o.put('%'); break;
      default: o.put('%'); o.put(*f); break;
    }
  }
  if (n) buf[o.i < n ? o.i : n - 1] = 0;
  return o.i;
}
size_t format(char* out, size_t n, const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); size_t r = vformat(out, n, fmt, ap); va_end(ap); return r;
}
}  // namespace verino
