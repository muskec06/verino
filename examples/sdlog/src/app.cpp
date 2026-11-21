// SD card data logger: reads the sample period from CONFIG.TXT ("interval_ms=..."), then appends one line per
// sample to LOG.CSV and closes the file each time, so a power cut loses at most the line being written.
#include <verino.h>
#include <verino_fs.h>
#include <stdlib.h>
#include <string.h>
#include "pins.h"

vr::Spi spi{pins::SPI_SD};
vr::fs::SdCard sd{spi, pins::SD_CS};

VR_APP() {
  vr::Err e = sd.begin();
  if (e != vr::Err::Ok) vr::log::fatal("SD no card or no FAT (%u)", unsigned(e));
  vr::log::info("SD card %u MB, %u KB free", unsigned(sd.sectors() / 2048), unsigned(sd.free_kb()));

  uint32_t interval = 1000;
  vr::fs::File f;
  char line[48];
  if (f.open(sd, "/CONFIG.TXT", vr::fs::Read) == vr::Err::Ok) {
    while (f.read_line(line, sizeof line))
      if (strncmp(line, "interval_ms=", 12) == 0) interval = uint32_t(strtoul(line + 12, nullptr, 10));
    f.close();
  }
  vr::log::info("SD interval %u ms", unsigned(interval));

  if (!sd.exists("/LOG.CSV") && f.open(sd, "/LOG.CSV", vr::fs::Write) == vr::Err::Ok) {
    f.write("sample,ms\n");
    f.close();
  }
  for (uint32_t n = 1; n <= 5; ++n) {
    vr::delay_ms(interval);
    if (f.open(sd, "/LOG.CSV", vr::fs::Append) != vr::Err::Ok) vr::log::fatal("SD cannot open LOG.CSV");
    f.print("%u,%u\n", unsigned(n), unsigned(vr::millis()));
    f.close();
    vr::log::info("SD logged %u", unsigned(n));
  }
  vr::log::info("SD done, LOG.CSV %d bytes", int(sd.size("/LOG.CSV")));
  for (;;) vr::delay_ms(1000);
}
