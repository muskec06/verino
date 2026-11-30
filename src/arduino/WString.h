// Arduino String for the compatibility layer, without heap: the text lives in the object, at most
// VR_ARDUINO_STRING_MAX characters (default 63). Longer results are cut and String::truncated() says so; Arduino
// code that builds long texts in a String should use a char buffer instead. The common members are here
// (constructors from text and numbers, +=, +, comparisons, indexOf, substring, toInt, toFloat, trim, case);
// reserve() succeeds up to the capacity. Change note 0017.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef VR_ARDUINO_STRING_MAX
#define VR_ARDUINO_STRING_MAX 63
#endif

class __FlashStringHelper;

class String {
 public:
  String(const char* s = "") { append(s ? s : "", s ? strlen(s) : 0); }
  String(const __FlashStringHelper* s) : String(reinterpret_cast<const char*>(s)) {}
  String(const String& o) = default;
  String& operator=(const String& o) = default;
  explicit String(char c) { append(&c, 1); }
  explicit String(int v, unsigned char base = 10) { number(long(v), base); }
  explicit String(unsigned int v, unsigned char base = 10) { unumber(v, base); }
  explicit String(long v, unsigned char base = 10) { number(v, base); }
  explicit String(unsigned long v, unsigned char base = 10) { unumber(v, base); }
  explicit String(unsigned char v, unsigned char base = 10) { unumber(v, base); }
  explicit String(float v, unsigned char decimals = 2) { fnumber(v, decimals); }
  explicit String(double v, unsigned char decimals = 2) { fnumber(v, decimals); }

  unsigned int length() const { return len_; }
  bool isEmpty() const { return len_ == 0; }
  const char* c_str() const { return buf_; }
  bool reserve(unsigned int n) { return n <= VR_ARDUINO_STRING_MAX; }
  bool truncated() const { return cut_; }
  char charAt(unsigned int i) const { return i < len_ ? buf_[i] : 0; }
  char operator[](unsigned int i) const { return charAt(i); }
  char& operator[](unsigned int i) { static char dummy; return i < len_ ? buf_[i] : (dummy = 0); }
  void setCharAt(unsigned int i, char c) { if (i < len_) buf_[i] = c; }
  void toCharArray(char* out, unsigned int n, unsigned int from = 0) const {
    if (!n) return;
    unsigned int k = from < len_ ? len_ - from : 0;
    if (k > n - 1) k = n - 1;
    memcpy(out, buf_ + (from < len_ ? from : len_), k);
    out[k] = 0;
  }

  bool concat(const String& s) { return append(s.buf_, s.len_); }
  bool concat(const char* s) { return s && append(s, strlen(s)); }
  bool concat(char c) { return append(&c, 1); }
  template <class T> bool concat(T v) { return concat(String(v)); }
  template <class T> String& operator+=(const T& v) { concat(v); return *this; }
  String& operator+=(const char* s) { concat(s); return *this; }
  String& operator+=(char c) { concat(c); return *this; }

  int compareTo(const String& s) const { return strcmp(buf_, s.buf_); }
  bool equals(const String& s) const { return len_ == s.len_ && compareTo(s) == 0; }
  bool equalsIgnoreCase(const String& s) const {
    if (len_ != s.len_) return false;
    for (unsigned int i = 0; i < len_; ++i)
      if (lower(buf_[i]) != lower(s.buf_[i])) return false;
    return true;
  }
  bool operator==(const String& s) const { return equals(s); }
  bool operator==(const char* s) const { return s && strcmp(buf_, s) == 0; }
  bool operator!=(const String& s) const { return !equals(s); }
  bool operator!=(const char* s) const { return !(*this == s); }
  bool operator<(const String& s) const { return compareTo(s) < 0; }
  bool operator>(const String& s) const { return compareTo(s) > 0; }
  bool startsWith(const String& s) const { return s.len_ <= len_ && strncmp(buf_, s.buf_, s.len_) == 0; }
  bool endsWith(const String& s) const { return s.len_ <= len_ && strcmp(buf_ + len_ - s.len_, s.buf_) == 0; }

  int indexOf(char c, unsigned int from = 0) const {
    for (unsigned int i = from; i < len_; ++i)
      if (buf_[i] == c) return int(i);
    return -1;
  }
  int indexOf(const String& s, unsigned int from = 0) const {
    if (from > len_) return -1;
    const char* p = strstr(buf_ + from, s.buf_);
    return p ? int(p - buf_) : -1;
  }
  int lastIndexOf(char c) const {
    for (unsigned int i = len_; i-- > 0;)
      if (buf_[i] == c) return int(i);
    return -1;
  }
  String substring(unsigned int from, unsigned int to = 0xFFFF) const {
    if (from > to) { unsigned int t = from; from = to; to = t; }
    if (to > len_) to = len_;
    String r;
    if (from < to) r.append(buf_ + from, to - from);
    return r;
  }
  long toInt() const { return strtol(buf_, nullptr, 10); }
  float toFloat() const { return strtof(buf_, nullptr); }
  double toDouble() const { return strtod(buf_, nullptr); }
  void trim() {
    unsigned int a = 0, b = len_;
    while (a < b && space(buf_[a])) ++a;
    while (b > a && space(buf_[b - 1])) --b;
    memmove(buf_, buf_ + a, b - a);
    len_ = b - a;
    buf_[len_] = 0;
  }
  void toUpperCase() { for (unsigned int i = 0; i < len_; ++i) if (buf_[i] >= 'a' && buf_[i] <= 'z') buf_[i] -= 32; }
  void toLowerCase() { for (unsigned int i = 0; i < len_; ++i) buf_[i] = lower(buf_[i]); }
  void replace(char a, char b) { for (unsigned int i = 0; i < len_; ++i) if (buf_[i] == a) buf_[i] = b; }
  void remove(unsigned int from, unsigned int n = 0xFFFF) {
    if (from >= len_) return;
    if (n > len_ - from) n = len_ - from;
    memmove(buf_ + from, buf_ + from + n, len_ - from - n);
    len_ -= n;
    buf_[len_] = 0;
  }

 private:
  bool append(const char* s, size_t n) {
    size_t room = VR_ARDUINO_STRING_MAX - len_;
    if (n > room) { n = room; cut_ = true; }
    memcpy(buf_ + len_, s, n);
    len_ += unsigned(n);
    buf_[len_] = 0;
    return !cut_;
  }
  void unumber(unsigned long v, unsigned char base) {
    char t[34];
    unsigned int i = sizeof t;
    t[--i] = 0;
    if (base < 2 || base > 36) base = 10;
    do { unsigned d = unsigned(v % base); t[--i] = char(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
    append(t + i, sizeof t - 1 - i);
  }
  void number(long v, unsigned char base) {
    if (v < 0 && base == 10) { append("-", 1); unumber(0ul - static_cast<unsigned long>(v), base); }
    else unumber(static_cast<unsigned long>(v), base);
  }
  void fnumber(double v, unsigned char decimals) {
    if (v < 0) { append("-", 1); v = -v; }
    double r = 0.5;
    for (unsigned char i = 0; i < decimals; ++i) r /= 10;
    v += r;
    unsigned long whole = static_cast<unsigned long>(v);
    unumber(whole, 10);
    if (decimals) append(".", 1);
    v -= double(whole);
    for (unsigned char i = 0; i < decimals; ++i) { v *= 10; int d = int(v); append(&("0123456789"[d]), 1); v -= d; }
  }
  static char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
  static bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

  char buf_[VR_ARDUINO_STRING_MAX + 1] = {0};
  unsigned int len_ = 0;
  bool cut_ = false;
};

inline String operator+(String a, const String& b) { a.concat(b); return a; }
inline String operator+(String a, const char* b) { a.concat(b); return a; }
inline String operator+(String a, char b) { a.concat(b); return a; }
inline String operator+(const char* a, const String& b) { String r(a); r.concat(b); return r; }
