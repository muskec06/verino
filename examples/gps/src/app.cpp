// GPS sentences over a UART: Uart, read_line, without blocking.
#include <verino.h>
#include "pins.h"

vr::Uart gps{pins::UART_GPS, 9600};

VR_APP() {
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
