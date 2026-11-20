// Print and Stream of the Arduino compatibility layer. No vtables (Core policy D-012): a
// derived class hands its byte writer to the Print constructor, and Stream reads go through
// another function pointer.
#pragma once
#include <stddef.h>
#include <stdint.h>

class __FlashStringHelper;

class Print {
 public:
  using Writer = size_t (*)(Print* self, const uint8_t* data, size_t n);
  explicit Print(Writer writer) : writer_(writer) {}
  size_t write(uint8_t b) { return writer_(this, &b, 1); }
  size_t write(const uint8_t* data, size_t n) { return writer_(this, data, n); }
  size_t write(const char* s);
  size_t write(const char* s, size_t n) { return write(reinterpret_cast<const uint8_t*>(s), n); }

  size_t print(const char* s) { return write(s); }
  size_t print(const __FlashStringHelper* s) { return write(reinterpret_cast<const char*>(s)); }
  size_t print(char c) { return write(uint8_t(c)); }
  size_t print(unsigned char v, int base = 10) { return print(static_cast<unsigned long>(v), base); }
  size_t print(int v, int base = 10) { return print(static_cast<long>(v), base); }
  size_t print(unsigned int v, int base = 10) { return print(static_cast<unsigned long>(v), base); }
  size_t print(long v, int base = 10);
  size_t print(unsigned long v, int base = 10);
  size_t print(long long v, int base = 10);
  size_t print(unsigned long long v, int base = 10);
  size_t print(double v, int digits = 2);

  size_t println() { return write("\r\n"); }
  template <class T> size_t println(T v) { size_t n = print(v); return n + println(); }
  template <class T> size_t println(T v, int arg) { size_t n = print(v, arg); return n + println(); }

 private:
  Writer writer_;
};

class Stream : public Print {
 public:
  using Reader = int (*)(Stream* self, bool consume);   // next byte or -1; consume = false peeks
  Stream(Writer writer, Reader reader = nullptr, int (*avail)(Stream*) = nullptr)
      : Print(writer), reader_(reader), avail_(avail) {}
  int available() { return avail_ ? avail_(this) : 0; }
  int read() { return reader_ ? reader_(this, true) : -1; }
  int peek() { return reader_ ? reader_(this, false) : -1; }
  void setTimeout(unsigned long) {}

 private:
  Reader reader_;
  int (*avail_)(Stream*);
};
