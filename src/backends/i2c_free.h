// A part that holds SDA low: the chip was reset, or a transfer broke off, in the middle of a read, and the part still waits for
// the clocks of the byte it was sending. Up to nine clocks end that byte and its acknowledge, then a STOP ends the transfer
// (NXP UM10204, 3.1.16). Shared by the backends that have both lines as GPIOs.
#pragma once
#include <verino.h>

namespace verino::detail {

// Lines: void scl(bool high), void sda(bool high) (open drain: high lets go), bool sda_high(), all with pull-ups on.
// True when SDA is high at the end. About 100 us at the longest; the pace is that of a 100 kHz bus.
template <class Lines>
bool free_i2c_bus(Lines&& l) {
  l.sda(true);
  l.scl(true);
  delay_us(5);
  for (int i = 0; i < 9 && !l.sda_high(); ++i) {
    l.scl(false);
    delay_us(5);
    l.scl(true);
    delay_us(5);
  }
  if (!l.sda_high()) return false;
  l.scl(false);   // STOP: SDA rises while SCL is high
  delay_us(5);
  l.sda(false);
  delay_us(5);
  l.scl(true);
  delay_us(5);
  l.sda(true);
  delay_us(5);
  return l.sda_high();
}

}  // namespace verino::detail
