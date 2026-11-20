// FreeRTOS with Verino (verino_rtos.h): an interrupt hands button presses to the main task through a
// queue, a second task shares the SPI bus with it, a mutex guards a shared counter, a signal tells the main
// task that the reader has started. Times are milliseconds; waits last at least the time asked.
// The FreeRTOS C API stays available (handle()) for what the layer leaves out.
#include <verino.h>
#include <verino_rtos.h>
#include "pins.h"

vr::Pin led{pins::LED, vr::Output};
vr::Pin btn{pins::BTN, vr::InputPullup};
vr::Spi spi{pins::SPI_MAIN};
vr::SpiDevice flash{spi, pins::FLASH_CS, vr::mhz(8)};

vr::Queue<uint32_t, 8> presses;   // press times in ms, from the interrupt
vr::Mutex stats_lock;
uint32_t status_reads = 0;        // guarded by stats_lock
vr::Signal reader_up;

static void on_press() { presses.send(vr::millis()); }   // interrupt: send() never waits there

static vr::Task<3072> reader{"reader", 5, [] {   // a second task on the same SPI bus
  reader_up.give();
  for (;;) {
    uint8_t cmd = 0x05, status = 0;   // read status register; the bus call locks the bus itself
    if (flash.write_read(&cmd, 1, &status, 1) == vr::Err::Busy) vr::log::warn("SPI busy");
    {
      vr::Lock l{stats_lock, 10};
      if (l) ++status_reads;
    }
    vr::delay_ms(250);
  }
}};

VR_APP() {
  btn.on_falling(on_press);
  if (reader.start() != vr::Err::Ok) vr::log::fatal("RTOS reader task not started");
  if (!reader_up.wait(1000)) vr::log::fatal("RTOS reader silent");
  vr::log::info("RTOS ready");

  vr::Every blink{500};
  for (;;) {
    if (auto t = presses.receive(10)) {   // waits up to 10 ms, then blinks
      uint8_t cmd = 0x9F, id[3] = {};
      flash.write_read(&cmd, 1, id, 3);
      uint32_t reads = 0;
      {
        vr::Lock l{stats_lock, 10};
        if (l) reads = status_reads;
      }
      vr::log::info("RTOS press at %u ms, flash id %02x%02x%02x, status reads %u, reader stack free %u",
                    unsigned(*t), id[0], id[1], id[2], unsigned(reads), unsigned(reader.stack_free()));
    }
    if (blink) led.toggle();
  }
}
