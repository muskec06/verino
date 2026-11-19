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
volatile bool pressed = false;

VR_APP() {
  btn.on_falling([](void*) { pressed = true; });
  uint8_t id = 0, cmd = 0x9F, jedec[3];
  sensor.read_reg(0xD0, &id, 1);
  flash.write_read(&cmd, 1, jedec, 3);
  uart.print("id=%02x jedec=%02x\r\n", id, jedec[0]);
  char line[32];
  vr::Every blink{500};
  for (;;) {
    if (blink || pressed) { pressed = false; led.toggle(); }
    if (uart.read_line(line, sizeof line)) vr::log::info("%s", line);
  }
}
