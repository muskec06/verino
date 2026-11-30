// Print and Stream of the Arduino compatibility layer. Print's write() can be overridden, as in Arduino: display
// libraries (Adafruit GFX and the like) derive from Print and override write(uint8_t). The layer is opt-in,
// so Core keeps D-012 (no vtables); change note 0017. A class may instead hand a byte writer to the
// constructor (Serial does), and Stream reads go through a function pointer.
#pragma once
#include <stddef.h>
#include <stdint.h>

class __FlashStringHelper;
class String;

class Print {
 public:
  using Writer = size_t (*)(Print* self, const uint8_t* data, size_t n);
  Print() : writer_(nullptr) {}
  explicit Print(Writer writer) : writer_(writer) {}
  virtual size_t write(uint8_t b) { return writer_ ? writer_(this, &b, 1) : 0; }
  virtual size_t write(const uint8_t* data, size_t n) {
    if (writer_) return writer_(this, data, n);
    size_t k = 0;
    while (n--) k += write(*data++);
    return k;
  }
  virtual int availableForWrite() { return 0; }
  virtual void flush() {}
  size_t write(const char* s);
  size_t write(const char* s, size_t n) { return write(reinterpret_cast<const uint8_t*>(s), n); }

  size_t print(const char* s) { return write(s); }
  size_t print(const String& s);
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
