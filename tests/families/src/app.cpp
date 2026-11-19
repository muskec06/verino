// Uses every Core peripheral so each backend is compiled and linked completely.
#include <verino.h>
#include "pins.h"

vr::Pin led{pins::LED, vr::Output};
vr::Pin btn{pins::BTN, vr::InputPullup};
vr::I2c i2c{pins::I2C_MAIN};
vr::I2cDevice sensor{i2c, 0x76};
vr::Spi spi{pins::SPI_MAIN};
vr::SpiDevice flash{spi, pins::CS, vr::mhz(8)};
vr::Uart uart{pins::UART_MAIN, 115200};
vr::AnalogIn pot{pins::POT};
vr::Pwm dim{pins::DIM, 1000};
vr::Counter pulses{pins::COUNT, vr::Counter::Edge::Falling};
vr::Encoder knob{pins::ENC_A, pins::ENC_B};
volatile uint32_t ticks = 0;
vr::Timer tick{vr::hz(100), [](void*) { ++ticks; }};
volatile bool pressed = false;
volatile uint32_t presses = 0;   // changed in the interrupt, read in several steps below

VR_APP() {
  btn.on_falling([](void*) { pressed = true; ++presses; });
  btn.on_rising([](void*) {});    // both edges on one pin
  uint8_t id = 0, cmd = 0x9F, jedec[3];
  sensor.read_reg(0xD0, &id, 1);
  flash.write_read(&cmd, 1, jedec, 3);
  uart.print("id=%02x jedec=%02x\r\n", id, jedec[0]);
  char line[32];
  vr::Every blink{500};
  for (;;) {
    if (blink || pressed) { pressed = false; led.toggle(); dim.set_duty_permille(uint16_t(presses % 1001)); }
    if (uart.read_line(line, sizeof line)) {
      uint32_t n;
      { vr::NoIrq lock; n = presses; presses = 0; }   // read and clear without losing a press
      vr::log::info("%s (%u presses, pot %u mV, %u pulses, knob %d, %u ticks)", line, unsigned(n),
                    unsigned(pot.read_mv().value_or(0)), unsigned(pulses.count()), int(knob.position()),
                    unsigned(ticks));
    }
  }
}
