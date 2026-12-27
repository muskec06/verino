// Partition example: a recorder that adds records to raw flash. After each restart it finds the end of what is there and goes on.
// The third start shows what flash does with a second write to the same place, then erases the first sector.
#include <verino.h>
#include <verino_partition.h>
#include "esp_system.h"

struct Record {
  uint32_t number;   // from 0; all ones: free
  uint32_t value;
  uint64_t at_ms;    // since this start
  uint32_t check;    // a record cut short by a power failure does not match
  uint32_t reserved;
};

vr::Partition flash{"log"};

static uint32_t check_of(const Record& r) { return ~(r.number * 31u + r.value + uint32_t(r.at_ms) + uint32_t(r.at_ms >> 32)); }

static uint32_t count_records() {   // stops at the first free or broken place
  Record r;
  uint32_t n = 0;
  while (flash.read(n * sizeof r, &r, sizeof r) == vr::Err::Ok && r.number == n && r.check == check_of(r)) ++n;
  return n;
}

VR_APP() {
  uint32_t n = count_records();
  vr::log::info("LOG %u KB, sector %u, %u records from before", unsigned(flash.size() / 1024), unsigned(flash.sector()), unsigned(n));
  if (n == 0) flash.erase_all();
  if (n < 8) {
    for (int i = 0; i < 4; ++i, ++n) {
      Record r{n, n * n, vr::millis64(), 0, 0};
      r.check = check_of(r);
      if (flash.write(n * sizeof r, &r, sizeof r) != vr::Err::Ok) vr::log::error("LOG write failed");
      vr::delay_ms(50);
    }
    esp_restart();
  }

  Record r;
  flash.read(7 * sizeof r, &r, sizeof r);
  vr::log::info("LOG record 7 holds %u", unsigned(r.value));
  const uint32_t a = 0xFFFF0F0F, b = 0x00FFFF00;
  uint32_t both = 0;
  const size_t place = flash.sector();   // the second sector is still free
  flash.write(place, &a, 4);
  flash.write(place, &b, 4);
  flash.read(place, &both, 4);
  vr::log::info("LOG written twice %x", unsigned(both));
  vr::log::info("LOG outside: %s", flash.write(flash.size() - 2, &a, 4) == vr::Err::Invalid ? "refused" : "written");
  flash.erase(0, flash.sector());
  flash.read(place, &both, 4);
  vr::log::info("LOG after erase %u records, next sector %x", unsigned(count_records()), unsigned(both));
  for (;;) vr::delay_ms(1000);
}
