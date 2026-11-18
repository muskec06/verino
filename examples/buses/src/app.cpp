// SPI flash ID and GPS sentences: Spi, SpiDevice, Uart and read_line, without blocking.
#include <verino.h>
#include "pins.h"

vr::Spi spi{pins::SPI_MAIN};
vr::SpiDevice flash{spi, pins::FLASH_CS, vr::mhz(8), vr::SpiMode0};
vr::Uart gps{pins::UART_GPS, 9600};

VR_APP() {
  uint8_t cmd = 0x9F, id[3] = {};
  if (flash.write_read(&cmd, 1, id, 3) == vr::Err::Ok)
    vr::log::info("flash JEDEC id %02x %02x %02x", id[0], id[1], id[2]);
  else
    vr::log::error("flash not answering");

  gps.write("$PMTK220,1000*1F\r\n");   // one fix per second
  char line[83];                       // NMEA sentences are at most 82 characters
  vr::Every report{5000};
  uint32_t sentences = 0;
  for (;;) {
    if (gps.read_line(line, sizeof line)) {   // returns at once when no full line is there
      ++sentences;
      if (line[0] == '$' && line[3] == 'G' && line[4] == 'G' && line[5] == 'A') vr::log::info("%s", line);
    }
    if (report) vr::log::info("%u sentences", unsigned(sentences));
  }
}
