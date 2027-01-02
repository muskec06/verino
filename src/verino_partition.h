// Verino flash partition (opt-in: #include <verino_partition.h>). Apache-2.0.
//
// Raw bytes in a data partition of the ESP32's flash: a logger's records, a table, a recording. For settings use vr::Settings, for files vr::fs.
//   partitions.csv:   log, data, 0x40, , 256K        (subtype 0x40..0xFE: the application's own)
//   vr::Partition log{"log"};                         // the name in partitions.csv
//   log.erase(0, log.sector());                       // whole sectors; erased bytes read 0xFF
//   log.write(offset, &record, sizeof record);
//   log.read(offset, &record, sizeof record);
//
// Flash rules, which this class does not hide: a write only turns ones into zeros, so erase a sector before you write it again; a sector lasts
// about 100 000 erases, so go round the whole partition instead of erasing one sector often; power can fail in the middle of a write or an
// erase, so give records a checksum. Erasing 4 KB takes tens of milliseconds, and code in flash does not run meanwhile.
//
// Err::Invalid: no such data partition, outside the partition, or erase() not on whole sectors; Err::Busy: read-only, or the flash failed.
// An encrypted partition takes writes in blocks of 16 bytes (write_size()).
//
// ESP32 family and native only: STM32, nRF52 and i.MX RT have no partition table. Native: a test makes the partition with
// native::partition("log", 65536); it holds its bytes until native::reset(), and a write there only clears bits too.
#pragma once
#include "verino.h"

#if defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21) || defined(VR_BACKEND_MCUX)
#error "verino_partition.h: this chip has no partition table; use vr::Settings (verino_settings.h) or the vendor's flash driver"
#endif

namespace verino {

class Partition {
 public:
  explicit Partition(const char* name) : name_(name) {}
  Partition(const Partition&) = delete;
  Partition& operator=(const Partition&) = delete;

  Err begin();                      // called by every function below when it was not yet
  size_t size() { return begin() == Err::Ok ? size_ : 0; }
  size_t sector() { return begin() == Err::Ok ? sector_ : 0; }       // 4096
  size_t write_size() { return begin() == Err::Ok ? write_ : 0; }    // 1; 16 when encrypted

  Err read(size_t offset, void* out, size_t n);
  Err write(size_t offset, const void* data, size_t n);
  Err erase(size_t offset, size_t n);
  Err erase_all() { return erase(0, size()); }

 private:
  bool inside(size_t offset, size_t n) const { return offset <= size_ && n <= size_ - offset; }
  const char* name_;
  const void* part_ = nullptr;
  size_t size_ = 0, sector_ = 0, write_ = 0;
};

}  // namespace verino

#if defined(ESP_PLATFORM)
#include "backends/espidf_partition.ipp"
#else
namespace verino::native {
void partition(const char* name, size_t size);   // makes an erased data partition; size in whole sectors of 4096 bytes
}
#endif
