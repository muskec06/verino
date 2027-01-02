// vr::fs (verino_fs.h): SD card in SPI mode under FatFs. Apache-2.0.
// Sources for the card protocol: SD Physical Layer Simplified Specification 9.10, chapter 7 (SPI mode).
#include "verino_fs.h"

#include <string.h>
#include <time.h>

#if defined(ESP_PLATFORM)
#include "diskio_impl.h"
#else
#include "third_party/fatfs/diskio.h"
#endif

#if !defined(ESP_PLATFORM) && !defined(USE_HAL_DRIVER) && !defined(VR_BACKEND_MCUX) && !defined(VR_BACKEND_NRF52) && !defined(VR_BACKEND_NUMICRO) && !defined(VR_BACKEND_SAMD21)
#define VR_FS_NATIVE 1
#include <map>
#include <vector>
#else
#define VR_FS_NATIVE 0
#endif

namespace verino::fs {
namespace {
SdCard* g_card = nullptr;   // one card per program (FatFs drive)
#if !VR_FS_NATIVE
constexpr uint8_t kFF[32] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                             0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
#endif
Err map(FRESULT r) {
  switch (r) {
    case FR_OK: return Err::Ok;
    case FR_NOT_READY:
    case FR_TIMEOUT: return Err::Timeout;
    case FR_DISK_ERR:
    case FR_INT_ERR: return Err::Busy;
    default: return Err::Invalid;   // no file, exists, denied, no file system, bad name, ...
  }
}

#if VR_FS_NATIVE
struct SimCard {
  uint32_t sectors = 16384;   // 8 MiB
  std::map<uint32_t, std::vector<uint8_t>> data;   // absent sector = zeros (blank card)
};
SimCard& sim() {
  static SimCard c;
  return c;
}
#endif
}  // namespace

// --- card protocol (SPI mode) ---
#if !VR_FS_NATIVE
void SdCard::select() { cs_.low(); }
void SdCard::deselect() {
  cs_.high();
  uint8_t r;
  xfer(kFF, &r, 1, now_hz_);   // one more clock with CS high: the card lets go of MISO
}
void SdCard::xfer(const uint8_t* w, uint8_t* r, size_t n, uint32_t hz) {
  // Always full duplex with FFh while reading: the card needs MOSI high between its replies.
  uint8_t sink[sizeof kFF];
  while (n) {
    size_t k = n < sizeof kFF ? n : sizeof kFF;
    spi_.transfer(kNoPin, hz, SpiMode0, w ? w : kFF, k, r ? r : sink, k, true);
    if (w) w += k;
    if (r) r += k;
    n -= k;
  }
}
bool SdCard::wait_ready(uint32_t ms) {
  uint8_t b = 0;
  for (uint32_t t = millis();;) {
    xfer(nullptr, &b, 1, now_hz_);
    if (b == 0xFF) return true;
    if (millis() - t > ms) return false;
  }
}
// Sends a command and returns R1 (bit 7 set: no answer). extra: the rest of R3 / R7 (4 bytes).
uint8_t SdCard::command(uint8_t cmd, uint32_t arg, uint8_t* extra, size_t extra_n) {
  if (cmd & 0x80) {   // ACMD: CMD55 first
    uint8_t r = command(55, 0);
    if (r > 1) return r;
    cmd &= 0x7F;
  }
  deselect();
  select();
  if (cmd != 0 && !wait_ready(500)) return 0xFF;
  const uint8_t f[6] = {uint8_t(0x40 | cmd), uint8_t(arg >> 24), uint8_t(arg >> 16), uint8_t(arg >> 8), uint8_t(arg),
                        uint8_t(cmd == 0 ? 0x95 : cmd == 8 ? 0x87 : 0x01)};   // CRC only checked for CMD0 and CMD8
  xfer(f, nullptr, 6, now_hz_);
  uint8_t r = 0xFF;
  for (int i = 0; i < 10 && (r & 0x80); ++i) xfer(nullptr, &r, 1, now_hz_);   // NCR: 1..8 bytes
  if (extra_n && !(r & 0x80)) xfer(nullptr, extra, extra_n, now_hz_);
  return r;
}
bool SdCard::card_init() {
  now_hz_ = 400000;
  cs_.high();
  uint8_t sink[10];
  xfer(kFF, sink, 10, now_hz_);   // 80 clocks with CS high: the card enters native mode, ready for CMD0
  uint8_t r = 0xFF;
  for (int i = 0; i < 10 && r != 0x01; ++i) r = command(0, 0);   // GO_IDLE_STATE: SPI mode
  if (r != 0x01) {
    deselect();
    return false;
  }
  uint8_t r7[4] = {};
  const bool v2 = command(8, 0x1AA, r7, 4) == 0x01 && r7[2] == 0x01 && r7[3] == 0xAA;   // SEND_IF_COND
  bool ready = false;
  for (uint32_t t = millis(); millis() - t < 1000;) {   // ACMD41 until the card leaves idle (up to 1 s)
    if (command(0x80 | 41, v2 ? 0x40000000u : 0) == 0) {
      ready = true;
      break;
    }
    delay_ms(1);
  }
  block_addr_ = false;
  if (ready && v2) {
    uint8_t ocr[4] = {};
    if (command(58, 0, ocr, 4) == 0) block_addr_ = ocr[0] & 0x40;   // CCS: SDHC/SDXC
  }
  if (ready && !block_addr_) ready = command(16, 512) == 0;   // SDSC: 512-byte blocks
  if (ready) {   // CSD (CMD9): the card's size
    uint8_t csd[16] = {}, tok = 0xFF;
    if (command(9, 0) == 0) {
      for (uint32_t t = millis(); tok == 0xFF && millis() - t < 100;) xfer(nullptr, &tok, 1, now_hz_);
      if (tok == 0xFE) {
        uint8_t crc[2];
        xfer(nullptr, csd, 16, now_hz_);
        xfer(nullptr, crc, 2, now_hz_);
        if ((csd[0] >> 6) == 1) {   // CSD 2.0: (C_SIZE + 1) * 512 KiB
          sectors_ = ((uint32_t(csd[7] & 0x3F) << 16 | uint32_t(csd[8]) << 8 | csd[9]) + 1) * 1024u;
        } else {                    // CSD 1.0
          const uint32_t c_size = (uint32_t(csd[6] & 3) << 10) | (uint32_t(csd[7]) << 2) | (csd[8] >> 6);
          const uint32_t mult = ((csd[9] & 3) << 1) | (csd[10] >> 7);
          sectors_ = ((c_size + 1) << (mult + 2)) << (csd[5] & 0x0F) >> 9;
        }
      }
    }
  }
  deselect();
  now_hz_ = hz_;
  return ready;
}
bool SdCard::read_blocks(uint8_t* buf, uint32_t lba, uint32_t n) {
  for (; n; --n, ++lba, buf += 512) {
    bool ok = command(17, block_addr_ ? lba : lba * 512u) == 0;
    uint8_t tok = 0xFF;
    for (uint32_t t = millis(); ok && tok == 0xFF;) {
      xfer(nullptr, &tok, 1, now_hz_);
      if (millis() - t > 200) break;
    }
    ok = ok && tok == 0xFE;
    if (ok) {
      uint8_t crc[2];
      xfer(nullptr, buf, 512, now_hz_);
      xfer(nullptr, crc, 2, now_hz_);
    }
    deselect();
    if (!ok) return false;
  }
  return true;
}
bool SdCard::write_blocks(const uint8_t* buf, uint32_t lba, uint32_t n) {
  for (; n; --n, ++lba, buf += 512) {
    bool ok = command(24, block_addr_ ? lba : lba * 512u) == 0;
    if (ok) {
      const uint8_t start[2] = {0xFF, 0xFE};   // one byte gap, then the data token
      uint8_t resp = 0;
      xfer(start, nullptr, 2, now_hz_);
      xfer(buf, nullptr, 512, now_hz_);
      xfer(kFF, nullptr, 2, now_hz_);           // CRC (not checked in SPI mode)
      xfer(nullptr, &resp, 1, now_hz_);
      ok = (resp & 0x1F) == 0x05 && wait_ready(500);   // data accepted, then busy until programmed
    }
    deselect();
    if (!ok) return false;
  }
  return true;
}
bool SdCard::sync_card() {
  select();
  bool ok = wait_ready(500);
  deselect();
  return ok;
}
#else   // native: a card in RAM
void SdCard::select() {}
void SdCard::deselect() {}
void SdCard::xfer(const uint8_t*, uint8_t*, size_t, uint32_t) {}
bool SdCard::wait_ready(uint32_t) { return true; }
uint8_t SdCard::command(uint8_t, uint32_t, uint8_t*, size_t) { return 0; }
bool SdCard::card_init() {
  sectors_ = sim().sectors;
  return sectors_ != 0;
}
bool SdCard::read_blocks(uint8_t* buf, uint32_t lba, uint32_t n) {
  for (; n; --n, ++lba, buf += 512) {
    if (lba >= sim().sectors) return false;
    auto it = sim().data.find(lba);
    if (it == sim().data.end()) memset(buf, 0, 512);
    else memcpy(buf, it->second.data(), 512);
  }
  return true;
}
bool SdCard::write_blocks(const uint8_t* buf, uint32_t lba, uint32_t n) {
  for (; n; --n, ++lba, buf += 512) {
    if (lba >= sim().sectors) return false;
    sim().data[lba].assign(buf, buf + 512);
  }
  return true;
}
bool SdCard::sync_card() { return true; }
#endif

// --- FatFs glue ---
namespace {
DSTATUS d_init(BYTE) { return g_card ? 0 : STA_NOINIT; }
DSTATUS d_status(BYTE) { return g_card ? 0 : STA_NOINIT; }
DRESULT d_read(BYTE, BYTE* buf, uint32_t lba, UINT n) {
  return g_card && g_card->read_blocks(buf, lba, n) ? RES_OK : RES_ERROR;
}
DRESULT d_write(BYTE, const BYTE* buf, uint32_t lba, UINT n) {
  return g_card && g_card->write_blocks(buf, lba, n) ? RES_OK : RES_ERROR;
}
DRESULT d_ioctl(BYTE, BYTE cmd, void* out) {
  if (!g_card) return RES_NOTRDY;
  switch (cmd) {
    case CTRL_SYNC: return g_card->sync_card() ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT:
      if (!g_card->sectors()) return RES_ERROR;
      *static_cast<LBA_t*>(out) = g_card->sectors();
      return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD*>(out) = 512; return RES_OK;
    case GET_BLOCK_SIZE: *static_cast<DWORD*>(out) = 1; return RES_OK;
    default: return RES_PARERR;
  }
}
#if defined(ESP_PLATFORM)
const ff_diskio_impl_t kImpl = {&d_init, &d_status, &d_read, &d_write, &d_ioctl};
#endif
}  // namespace

const char* SdCard::full(const char* path, char* out, size_t n) const {
  verino::format(out, n, "%u:%s", unsigned(drive_), path);
  return out;
}

bool SdCard::mounted() const { return mounted_ && g_card == this; }

Err SdCard::begin() {
  if (mounted()) return Err::Ok;
  mounted_ = false;
  if (g_card && g_card != this) return Err::Busy;   // one card per program
  if (!card_init()) return Err::Timeout;
#if defined(ESP_PLATFORM)
  BYTE pdrv = 0xFF;
  if (ff_diskio_get_drive(&pdrv) != ESP_OK) return Err::Busy;
  drive_ = pdrv;
  ff_diskio_register(pdrv, &kImpl);
#endif
  g_card = this;
  char root[4];
  FRESULT r = f_mount(&fat_, full("", root, sizeof root), 1);
  if (r != FR_OK) return r == FR_NO_FILESYSTEM ? Err::Invalid : map(r);
  mounted_ = true;
  return Err::Ok;
}

Err SdCard::format() {
  if (g_card != this) {
    Err e = begin();
    if (e != Err::Ok && e != Err::Invalid) return e;
  }
  char root[4];
  full("", root, sizeof root);
  f_mount(nullptr, root, 0);
  mounted_ = false;
  static uint8_t work[FF_MAX_SS];
  const MKFS_PARM opt = {FM_ANY | FM_SFD, 0, 0, 0, 0};
  FRESULT r = f_mkfs(root, &opt, work, sizeof work);
  if (r != FR_OK) return map(r);
  r = f_mount(&fat_, root, 1);
  mounted_ = r == FR_OK;
  return map(r);
}

bool SdCard::exists(const char* path) {
  char p[80];
  FILINFO fi;
  return mounted() && f_stat(full(path, p, sizeof p), &fi) == FR_OK;
}
int32_t SdCard::size(const char* path) {
  char p[80];
  FILINFO fi;
  if (!mounted() || f_stat(full(path, p, sizeof p), &fi) != FR_OK || (fi.fattrib & AM_DIR)) return -1;
  return int32_t(fi.fsize);
}
Err SdCard::remove(const char* path) {
  char p[80];
  return mounted() ? map(f_unlink(full(path, p, sizeof p))) : Err::Invalid;
}
Err SdCard::mkdir(const char* path) {
  char p[80];
  return mounted() ? map(f_mkdir(full(path, p, sizeof p))) : Err::Invalid;
}
Err SdCard::rename(const char* from, const char* to) {
  char a[80], b[80];
  return mounted() ? map(f_rename(full(from, a, sizeof a), full(to, b, sizeof b))) : Err::Invalid;
}
uint32_t SdCard::free_kb() {
  char root[4];
  DWORD clusters = 0;
  FATFS* f = nullptr;
  if (!mounted() || f_getfree(full("", root, sizeof root), &clusters, &f) != FR_OK) return 0;
  return uint32_t(uint64_t(clusters) * f->csize / 2);
}

// --- files ---
Err File::open(SdCard& card, const char* path, Mode mode) {
  close();
  if (!card.mounted()) return Err::Invalid;
  static const BYTE kModes[] = {FA_READ, FA_WRITE | FA_CREATE_ALWAYS, FA_WRITE | FA_OPEN_APPEND,
                                FA_READ | FA_WRITE | FA_OPEN_EXISTING};
  char p[80];
  FRESULT r = f_open(&fil_, card.full(path, p, sizeof p), kModes[mode & 3]);
  open_ = r == FR_OK;
  return map(r);
}
size_t File::write(const uint8_t* data, size_t n) {
  UINT k = 0;
  return open_ && f_write(&fil_, data, UINT(n), &k) == FR_OK ? k : 0;
}
size_t File::write(const char* text) { return write(reinterpret_cast<const uint8_t*>(text), strlen(text)); }
size_t File::print(const char* fmt, ...) {
  char buf[128];
  va_list ap;
  va_start(ap, fmt);
  size_t n = vformat(buf, sizeof buf, fmt, ap);
  va_end(ap);
  return write(reinterpret_cast<const uint8_t*>(buf), n < sizeof buf ? n : sizeof buf - 1);
}
size_t File::read(uint8_t* buf, size_t n) {
  UINT k = 0;
  return open_ && f_read(&fil_, buf, UINT(n), &k) == FR_OK ? k : 0;
}
bool File::read_line(char* buf, size_t n) {
  if (!open_ || n == 0) return false;
  size_t k = 0;
  bool any = false;
  uint8_t c;
  while (read(&c, 1) == 1) {
    any = true;
    if (c == '\n') break;
    if (c != '\r' && k + 1 < n) buf[k++] = char(c);
  }
  buf[k] = 0;
  return any;
}
Err File::seek(uint32_t pos) { return open_ ? map(f_lseek(&fil_, pos)) : Err::Invalid; }
uint32_t File::position() const { return open_ ? uint32_t(f_tell(&fil_)) : 0; }
uint32_t File::size() const { return open_ ? uint32_t(f_size(&fil_)) : 0; }
Err File::sync() { return open_ ? map(f_sync(&fil_)) : Err::Invalid; }
Err File::close() {
  if (!open_) return Err::Ok;
  open_ = false;
  return map(f_close(&fil_));
}

}  // namespace verino::fs

#if !defined(ESP_PLATFORM)
// FatFs's disk layer for the one drive (ESP32: registered with ESP-IDF's diskio instead).
extern "C" {
DSTATUS disk_initialize(BYTE pdrv) { return verino::fs::d_init(pdrv); }
DSTATUS disk_status(BYTE pdrv) { return verino::fs::d_status(pdrv); }
DRESULT disk_read(BYTE pdrv, BYTE* buf, LBA_t lba, UINT n) { return verino::fs::d_read(pdrv, buf, uint32_t(lba), n); }
DRESULT disk_write(BYTE pdrv, const BYTE* buf, LBA_t lba, UINT n) {
  return verino::fs::d_write(pdrv, buf, uint32_t(lba), n);
}
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* out) { return verino::fs::d_ioctl(pdrv, cmd, out); }
// File times: the wall clock once vr::net::sync_time has set it, else 2026-01-01 00:00.
DWORD get_fattime(void) {
  time_t now = time(nullptr);
  struct tm t {};
  if (now < 1767225600) now = 1767225600;   // 2026-01-01
  gmtime_r(&now, &t);
  return DWORD(t.tm_year - 80) << 25 | DWORD(t.tm_mon + 1) << 21 | DWORD(t.tm_mday) << 16 | DWORD(t.tm_hour) << 11 |
         DWORD(t.tm_min) << 5 | DWORD(t.tm_sec / 2);
}
}
#endif

#if VR_FS_NATIVE
namespace verino::native {
void sd_card(uint32_t sectors) {
  verino::fs::sim().sectors = sectors;
  verino::fs::sim().data.clear();
  verino::fs::g_card = nullptr;
}
}  // namespace verino::native
#endif
