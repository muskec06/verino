// Modbus RTU master over RS-485: configures an energy meter (unit 1), reads its voltage and frequency every
// second and switches the meter's alarm relay (coil 0) when the voltage goes above 240 V.
// Meter registers: input 0 = voltage in 0.1 V, input 1 = frequency in 0.1 Hz; holding 16 = sample period in ms.
#include <verino.h>
#include <verino_modbus.h>
#include "pins.h"

constexpr uint8_t kMeter = 1;
vr::Uart uart{pins::UART_RS485, 9600};
vr::Rs485 bus{uart, pins::RS485_DE};
vr::modbus::Master mb{bus};

VR_APP() {
  if (mb.write_register(kMeter, 16, 1000) == vr::Err::Ok) vr::log::info("MB config ok");
  uint16_t v[2];
  if (mb.read_input(9, 0, 1, v) == vr::Err::Timeout) vr::log::info("MB unit 9 timeout");   // nobody there
  if (mb.read_input(kMeter, 100, 1, v) == vr::Err::Nack) vr::log::info("MB exception %u", mb.exception());

  bool alarm = false;
  vr::Every every{1000};
  for (;;) {
    if (!every) {
      vr::delay_ms(5);
      continue;
    }
    vr::Err e = mb.read_input(kMeter, 0, 2, v);
    if (e != vr::Err::Ok) {
      vr::log::warn("MB meter read failed (%u)", unsigned(e));
      continue;
    }
    vr::log::info("MB meter %u.%u V %u.%u Hz", v[0] / 10, v[0] % 10, v[1] / 10, v[1] % 10);
    const bool high = v[0] > 2400;
    if (high != alarm && mb.write_coil(kMeter, 0, high) == vr::Err::Ok) {
      alarm = high;
      vr::log::info("MB alarm %s", alarm ? "on" : "off");
    }
  }
}
