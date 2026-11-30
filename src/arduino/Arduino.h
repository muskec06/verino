// Arduino compatibility layer (task B-09): enough of the Arduino core for libraries written against
// it to build unchanged on Verino (first proof: Adafruit BME280 with BusIO and Unified Sensor).
// Opt in per project with `custom_verino_arduino = yes` in platformio.ini: tools/verino_pre.py then
// adds this folder to the include path and defines ARDUINO=10819 and VR_ARDUINO_COMPAT.
//
// The app chooses the buses:  vr::I2c i2c{pins::I2C_MAIN};  VR_ARDUINO_WIRE(i2c);
//                             vr::Spi spi{pins::SPI_MAIN};  VR_ARDUINO_SPI(spi);
// A sketch may use setup() and loop() instead of VR_APP(): the layer then supplies the entry point
// (start of Verino Core, setup() once, loop() for ever with a yield between calls).
// Serial writes to the Verino log console. Pin numbers are Verino PinIds: GPIO numbers on ESP32,
// port * 16 + pin on STM32 (PA0..PH15 are defined below). String is fixed-size (WString.h, no heap).
// Not covered: EEPROM; a library that needs it stops at compile time.
#pragma once
#include "../verino.h"   // relative: libraries that include <Arduino.h> do not see Verino's path
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>    // declarations only: Arduino cores expose it and libraries (RTClib) call sprintf; Verino itself does not
#include <string.h>
#include <type_traits>

#ifndef ARDUINO
#define ARDUINO 10819
#endif

typedef uint8_t byte;
typedef bool boolean;
typedef uint16_t word;

#define HIGH 0x1
#define LOW 0x0
#define INPUT 0x0
#define OUTPUT 0x1
#define INPUT_PULLUP 0x2
#define INPUT_PULLDOWN 0x3
enum BitOrder : uint8_t { LSBFIRST = 0, MSBFIRST = 1 };
#define DEC 10
#define HEX 16
#define OCT 8
#define BIN 2

#define PI 3.1415926535897932384626433832795
#define HALF_PI 1.5707963267948966192313216916398
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define RAD_TO_DEG 57.295779513082320876798154814105

// Flash strings are plain strings here: there is no separate program memory to read from.
class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper*>(s))
#ifndef PSTR
#define PSTR(s) (s)
#endif
#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef pgm_read_byte
#define pgm_read_byte(p) (*reinterpret_cast<const uint8_t*>(p))
#endif
#ifndef pgm_read_word
#define pgm_read_word(p) (*reinterpret_cast<const uint16_t*>(p))
#endif
#ifndef pgm_read_dword
#define pgm_read_dword(p) (*reinterpret_cast<const uint32_t*>(p))
#endif
#ifndef pgm_read_float
#define pgm_read_float(p) (*reinterpret_cast<const float*>(p))
#endif
#ifndef pgm_read_ptr
#define pgm_read_ptr(p) (*reinterpret_cast<void* const*>(p))
#endif
#ifndef memcpy_P
#define memcpy_P memcpy
#endif
#ifndef strlen_P
#define strlen_P strlen
#endif
#ifndef strcmp_P
#define strcmp_P strcmp
#endif
#ifndef strcpy_P
#define strcpy_P strcpy
#endif

#define bit(b) (1UL << (b))
#define bitRead(v, b) (((v) >> (b)) & 0x01)
#define bitSet(v, b) ((v) |= (1UL << (b)))
#define bitClear(v, b) ((v) &= ~(1UL << (b)))
#define bitWrite(v, b, x) ((x) ? bitSet(v, b) : bitClear(v, b))
#define lowByte(w) ((uint8_t)((w) & 0xff))
#define highByte(w) ((uint8_t)((w) >> 8))
#define radians(deg) ((deg) * DEG_TO_RAD)
#define degrees(rad) ((rad) * RAD_TO_DEG)

// Templates, not the Arduino macros, so <algorithm> and std::min still work.
template <class A, class B> constexpr typename std::common_type<A, B>::type min(A a, B b) {
  using T = typename std::common_type<A, B>::type;
  return T(a) < T(b) ? T(a) : T(b);
}
template <class A, class B> constexpr typename std::common_type<A, B>::type max(A a, B b) {
  using T = typename std::common_type<A, B>::type;
  return T(a) < T(b) ? T(b) : T(a);
}
template <class T, class L, class H> constexpr T constrain(T x, L lo, H hi) { return x < lo ? T(lo) : x > hi ? T(hi) : x; }
template <class T> constexpr T sq(T x) { return x * x; }
inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
  return in_max == in_min ? out_min : (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
int digitalRead(uint8_t pin);
void vr_arduino_tone_poll();
inline void delay(unsigned long ms) { vr_arduino_tone_poll(); vr::delay_ms(uint32_t(ms)); vr_arduino_tone_poll(); }
inline void delayMicroseconds(unsigned int us) { vr::delay_us(us); }
inline unsigned long millis() { vr_arduino_tone_poll(); return vr::millis(); }
inline unsigned long micros() { return vr::micros(); }
// noInterrupts() holds interrupts off (vr::NoIrq: on ESP32 also the other core) until interrupts(); not
// nested, as in Arduino. yield() lets other FreeRTOS tasks of the same priority run.
void yield();
void interrupts();
void noInterrupts();

// attachInterrupt(digitalPinToInterrupt(pin), isr, FALLING | RISING | CHANGE) through the pin's vr::Pin.
#define RISING 0x01
#define FALLING 0x02
#define CHANGE 0x03
#define digitalPinToInterrupt(p) (p)
void attachInterrupt(uint8_t pin, void (*isr)(), int mode);
// analogRead: a vr::AnalogIn per pin (one-shot, 12-bit raw), scaled to analogReadResolution bits (10 as
// on AVR unless changed); -1 on a pin without an ADC input, with a log line.
int analogRead(uint8_t pin);
void analogReadResolution(uint8_t bits);   // 1..16
// analogWrite: PWM at 1 kHz through a vr::Pwm per pin (as Arduino-ESP32: 8 bit unless changed).
void analogWrite(uint8_t pin, int value);
void analogWriteResolution(uint8_t bits);   // 1..16
// tone: a 50 % square wave at frequency Hz on the pin (its PWM timer moves to that frequency); duration in ms
// (0: until noTone) ends at the next delay(), yield() or millis() after it ran out.
void tone(uint8_t pin, unsigned int frequency, unsigned long duration = 0);
void noTone(uint8_t pin);
// The sketch's own functions (see the top of this file).
void setup();
void loop();
void detachInterrupt(uint8_t pin);

// Port registers for libraries with a fast-pin path (Adafruit BusIO on ARM). STM32: the GPIO port's
// ODR / IDR; elsewhere a dummy register, which those libraries do not use.
volatile uint32_t* vr_arduino_port_out(uint8_t port);
volatile uint32_t* vr_arduino_port_in(uint8_t port);
#define digitalPinToPort(p) ((uint8_t)((p) >> 4))
#define digitalPinToBitMask(p) ((uint32_t)(1UL << ((p) & 15)))
#define portOutputRegister(port) (vr_arduino_port_out(port))
#define portInputRegister(port) (vr_arduino_port_in(port))

#if defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
// STM32 pin names as Verino PinIds.
#define VR_ARDUINO_PORT_PINS(L, n)                                                                        \
  constexpr uint8_t P##L##0 = n * 16 + 0, P##L##1 = n * 16 + 1, P##L##2 = n * 16 + 2, P##L##3 = n * 16 + 3, \
                    P##L##4 = n * 16 + 4, P##L##5 = n * 16 + 5, P##L##6 = n * 16 + 6, P##L##7 = n * 16 + 7, \
                    P##L##8 = n * 16 + 8, P##L##9 = n * 16 + 9, P##L##10 = n * 16 + 10, P##L##11 = n * 16 + 11, \
                    P##L##12 = n * 16 + 12, P##L##13 = n * 16 + 13, P##L##14 = n * 16 + 14, P##L##15 = n * 16 + 15;
VR_ARDUINO_PORT_PINS(A, 0)
VR_ARDUINO_PORT_PINS(B, 1)
VR_ARDUINO_PORT_PINS(C, 2)
VR_ARDUINO_PORT_PINS(D, 3)
VR_ARDUINO_PORT_PINS(E, 4)
VR_ARDUINO_PORT_PINS(H, 7)
#undef VR_ARDUINO_PORT_PINS
#endif

#include "Print.h"
#include "WString.h"

class HardwareSerial : public Stream {
 public:
  HardwareSerial();
  void begin(unsigned long) {}
  void end() {}
  void flush() {}
  explicit operator bool() const { return true; }
};
extern HardwareSerial Serial;
