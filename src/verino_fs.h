// Verino files on an SD card (opt-in: #include <verino_fs.h>). Apache-2.0.
//
//   vr::Spi spi{pins::SPI_SD};
//   vr::fs::SdCard sd{spi, pins::SD_CS};
//   if (sd.begin() != vr::Err::Ok) vr::log::error("no card");      // card start + FAT mount; call it yourself
//   vr::fs::File f;
//   if (f.open(sd, "/LOG.CSV", vr::fs::Append) == vr::Err::Ok) {
//     f.print("%u,%d\n", unsigned(vr::millis()), t);
//     f.close();                                                     // or sync(): data is on the card after it
//   }
//   char line[64];
//   if (f.open(sd, "/CONFIG.TXT", vr::fs::Read) == vr::Err::Ok) while (f.read_line(line, sizeof line)) ...
//
// SD and SDHC/SDXC cards in SPI mode (CMD0, CMD8, ACMD41, CMD58; single-block CMD17/CMD24), FAT12/16/32 by
// FatFs (ESP32: ESP-IDF's FatFs; STM32 and native: the copy in src/third_party/fatfs). Names are 8.3 (LOG.CSV,
// DATA/2026.TXT): no long names, the same on every target. One card per program; use it from one task. The card
// is not started by VR_APP (it may be missing): begin() returns Err::Timeout without a card, Err::Invalid when
// it has no FAT file system (format() makes one; it erases the card). Writes are buffered: close() or sync()
// before the power may go. Native: a simulated card in RAM (native::sd_card), formatted with format().
#pragma once
#include "verino.h"

#if defined(ESP_PLATFORM)
#include "ff.h"
#else
#include "third_party/fatfs/ff.h"
#endif

namespace verino::fs {

enum Mode : uint8_t {
  Read,        // existing file, from the start
  Write,       // created or emptied
  Append,      // created if missing, writes go to the end
  ReadWrite,   // existing file, read and overwrite from the start
};

class SdCard {
 public:
  SdCard(Spi& spi, PinId cs, uint32_t hz = mhz(10)) : spi_(spi), cs_(cs, Output), hz_(hz) {}
  SdCard(const SdCard&) = delete;
  SdCard& operator=(const SdCard&) = delete;
  Err begin();
  Err format();                       // a fresh FAT file system on the whole card: everything on it is lost
  bool mounted() const;
  bool exists(const char* path);
  int32_t size(const char* path);     // bytes, -1 when there is no such file
  Err remove(const char* path);       // a file or an empty directory
  Err mkdir(const char* path);
  Err rename(const char* from, const char* to);
  uint32_t free_kb();
  uint32_t sectors() const { return sectors_; }   // card size in 512-byte sectors (from its CSD)

  // Block layer, used by FatFs (public for the glue code; not for applications).
  bool read_blocks(uint8_t* buf, uint32_t lba, uint32_t n);
  bool write_blocks(const uint8_t* buf, uint32_t lba, uint32_t n);
  bool sync_card();

 private:
  friend class File;
  const char* full(const char* path, char* out, size_t n) const;   // "0:" + path
  bool card_init();
  uint8_t command(uint8_t cmd, uint32_t arg, uint8_t* extra = nullptr, size_t extra_n = 0);
  bool wait_ready(uint32_t ms);
  void select();
  void deselect();
  void xfer(const uint8_t* w, uint8_t* r, size_t n, uint32_t hz);

  Spi& spi_;
  Pin cs_;
  uint32_t hz_;
  uint32_t now_hz_ = 400000;
  bool block_addr_ = false;   // SDHC/SDXC: block numbers; SDSC: byte addresses
  bool mounted_ = false;
  uint8_t drive_ = 0;
  uint32_t sectors_ = 0;
  FATFS fat_{};
};

class File {
 public:
  File() = default;
  ~File() { close(); }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  Err open(SdCard& card, const char* path, Mode mode);
  bool is_open() const { return open_; }
  size_t write(const uint8_t* data, size_t n);
  size_t write(const char* text);
  size_t print(const char* fmt, ...);   // formatted with vr::format, at most 127 bytes per call
  size_t read(uint8_t* buf, size_t n);
  // One line into buf without "\r\n", cut to n - 1 characters; false at the end of the file.
  bool read_line(char* buf, size_t n);
  Err seek(uint32_t pos);
  uint32_t position() const;
  uint32_t size() const;
  Err sync();
  Err close();
 private:
  FIL fil_{};
  bool open_ = false;
};

}  // namespace verino::fs

#if !defined(ESP_PLATFORM) && !defined(USE_HAL_DRIVER) && !defined(VR_BACKEND_MCUX) && !defined(VR_BACKEND_NRF52) && !defined(VR_BACKEND_NUMICRO) && !defined(VR_BACKEND_SAMD21)
namespace verino::native {
// The simulated card behind vr::fs::SdCard on the host: a blank card with this many 512-byte sectors (0: no
// card); call it in setUp, then begin() and format(). At program start: a blank 8 MiB card.
void sd_card(uint32_t sectors);
}  // namespace verino::native
#endif
