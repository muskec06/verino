// vr::Settings on STM32F4, F7, H7, F1, G0 and L4 (plan C-16b, C-39), included by verino_settings.h only. Apache-2.0.
//
// A log-structured store in two areas at the end of flash: the last two sectors on F4 (F401/F411/F446:
// 2 x 128 KB), two groups of pages on F1, G0 and L4 (2 x 8 KB: 8 pages of 1 KB or 4 pages of 2 KB).
// Every set() appends a record; the last record of a key wins; erase() appends a tombstone. When the active
// sector is full, the other sector is erased and gets the live records, its header last. Power loss: a record carries a
// checksum and is ignored when torn; a sector without its header (a copy that did not finish) is never active, so the old sector still holds every value.
//
// F7: as the F4, with the last two sectors of 256 KB (F767: 2 to 4 s to erase one, and only when it is full).
//
// H7 (2 MB parts): the last two sectors of 128 KB, in bank 2, so the program in bank 1 runs on while they are written or erased. The unit is
// 32 bytes with ECC. A unit that a power loss cut short may fail its ECC, and reading it is then a bus fault: open() looks with the
// fault masked and rewrites the store at once if it finds such an end, so no later read meets it.
//
//   sector: [magic "VRS1"][sequence] records...
//   record: [tag 0x5A | kind | ns len | key len | data len][checksum] ns key data, padded to 4 bytes (the unit of the chip)
//
// Erasing a 128 KB sector takes 1..2 s on the chip (a group of pages ~100 ms), with the CPU stalled while it
// runs from flash: it only happens when an area fills up. The firmware must end below the store (checked:
// Err::Busy and a log line). Limits: values up to 1 KB, 64 keys over all namespaces.
//
// Programming units differ by family and a unit is written once only: F4 and F1 take 4 bytes (F1 as two
// half-words), G0 and L4 take 8 bytes (a double-word, with ECC on L4: a second write to it would fault).
// Records are padded to the unit and written through a small staging buffer (kAlign below).
#pragma once
#include <cstring>

#if defined(VR_BACKEND_NRF52)   // same layout as F1, G0 and L4: 2 x 8 KB in pages of 4 KB, a word at a time
#include "nrf.h"
#define FLASH_BASE 0u
#define FLASH_PAGE_SIZE 4096u
#define VR_FLASH_SIZE 0x100000u
#elif defined(VR_BACKEND_MCUX)   // RT1064: its own 4 MB behind FlexSPI2, 2 x 8 KB in sectors of 4 KB, a word at a time
#include "fsl_device_registers.h"
#define FLASH_BASE 0x70000000u
#define FLASH_PAGE_SIZE 4096u
#undef VR_FLASH_SIZE
#define VR_FLASH_SIZE 0x400000u
#elif defined(VR_BACKEND_NUMICRO)   // M031/M032: 2 x 8 KB in pages of 512 bytes, a word at a time; numicro.cpp runs the flash controller
#define FLASH_BASE (( uint32_t)0x00000000)   // written as in M031Series.h, which a program may include too
#define FLASH_PAGE_SIZE 512u
namespace verino::detail {
bool numicro_flash(bool program, uint32_t at, uint32_t w);
}
#elif defined(VR_BACKEND_SAMD21)   // SAM D21: 2 x 8 KB in rows of 256 bytes; samd21.cpp runs the flash controller
#define FLASH_BASE 0u
#define FLASH_PAGE_SIZE 256u
namespace verino::detail {
bool samd21_flash(uint32_t at, const uint8_t* d);   // erase a row, or write 32 bytes
}
#else
#include "vr_hal.h"
#endif

#if defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NUMICRO)
constexpr unsigned kAlignBytes = 4;
#elif defined(VR_STM32_SERIES_F4) || defined(VR_STM32_SERIES_F7)
constexpr unsigned kAlignBytes = 4;
#elif defined(VR_STM32_SERIES_F1)
constexpr unsigned kAlignBytes = 4;
#elif defined(VR_STM32_SERIES_G0) || defined(VR_STM32_SERIES_C0) || defined(VR_STM32_SERIES_L4) || defined(VR_STM32_SERIES_G4)
constexpr unsigned kAlignBytes = 8;
#elif defined(VR_BACKEND_SAMD21)
constexpr unsigned kAlignBytes = 32;   // a row takes eight writes between two erases, no more (DS 36.10)
#elif defined(VR_STM32_SERIES_H7)
constexpr unsigned kAlignBytes = 32;
#if VR_FLASH_SIZE != 0x200000
#error "vr::Settings on the STM32H7 covers the parts with 2 MB of flash; smaller ones have another sector map"
#endif
#else
#error "vr::Settings on STM32 covers the F4, F7, H7, F1, G0, C0, G4 and L4 series; other series need their flash layout"
#endif
#if !defined(VR_STM32_SERIES_F4) && (!defined(VR_FLASH_SIZE) || VR_FLASH_SIZE == 0)
#error "vr::Settings needs the board's flash size (VR_FLASH_SIZE from tools/verino_pre.py; board upload.maximum_size)"
#endif

#if defined(VR_BACKEND_NRF52)   // end of the firmware image (Nordic's nrf_common.ld)
extern "C" uint32_t __data_load_start, __data_start, __data_end;
#define _sidata __data_load_start
#define _sdata __data_start
#define _edata __data_end
#elif defined(VR_BACKEND_MCUX)   // NXP's linker script: the end of code, data and the functions copied to RAM
extern "C" uint32_t __DATA_END;
#elif defined(VR_BACKEND_NUMICRO)   // Nuvoton's linker script
extern "C" uint32_t __etext, __data_start__, __data_end__;
#define _sidata __etext
#define _sdata __data_start__
#define _edata __data_end__
#elif defined(VR_BACKEND_SAMD21)   // Microchip's linker script
extern "C" uint32_t _etext, _srelocate, _erelocate;
#define _sidata _etext
#define _sdata _srelocate
#define _edata _erelocate
#else
extern "C" uint32_t _sidata, _sdata, _edata;   // end of the firmware image (STM32Cube linker scripts)
#endif

namespace verino::detail {
namespace stm32_settings {

constexpr uint32_t kMagic = 0x31535256;   // "VRS1"
constexpr uint32_t kTag = 0x5A;
constexpr uint8_t kValue = 0, kString = 1, kGone = 2, kGoneAll = 3;
constexpr size_t kMaxData = 1024;
constexpr uint32_t kAlign = kAlignBytes;
constexpr uint32_t kHead = kAlign < 8 ? 8 : kAlign;   // sector header: magic and sequence in units of their own
constexpr uint32_t kArea = 8192;   // F1, G0, L4: bytes in each of the two areas
constexpr unsigned kMaxKeys = 64;   // distinct keys over all namespaces (compaction table)

struct Sector { uint32_t base, size, index; };

#if (defined(VR_STM32_SERIES_L4) || defined(VR_STM32_SERIES_G4)) && defined(VR_FLASH_SIZE)
constexpr uint32_t kBank2 = FLASH_BASE + VR_FLASH_SIZE / 2;   // L4 and G474 parts of 512 KB and more have two banks (DBANK on)
#endif

#if defined(VR_STM32_SERIES_F4)
// F4 sector map (RM0383 / RM0390): 4 x 16 KB, 64 KB, then 128 KB sectors.
inline Sector sector_at_end(unsigned from_end) {
  uint32_t total = FLASH_END - FLASH_BASE + 1;
  unsigned count = total <= 0x20000 ? 5 : 5 + (total - 0x20000) / 0x20000;
  unsigned i = count - 1 - from_end;
  uint32_t base = FLASH_BASE, size = 0;
  for (unsigned k = 0; k <= i; ++k) {
    base += size;
    size = k < 4 ? 0x4000 : k == 4 ? 0x10000 : 0x20000;
  }
  return {base, size, i};
}
#elif defined(VR_STM32_SERIES_F7)
// F7 with one bank (RM0410, RM0385: 4 x 32 KB, 128 KB, then 256 KB; RM0431, 512 KB parts: half of each). nDBANK = 1, as delivered.
inline Sector sector_at_end(unsigned from_end) {
  constexpr uint32_t small = VR_FLASH_SIZE <= 0x80000 ? 0x4000 : 0x8000, big = small * 8;
  const unsigned i = 4 + (VR_FLASH_SIZE - big) / big - from_end;   // sectors 0 to 4 are as large as one big one
  return {FLASH_BASE + big * (i - 4), big, i};
}
#elif defined(VR_STM32_SERIES_H7)
// RM0433: two banks of 8 x 128 KB. `index` counts within bank 2.
inline Sector sector_at_end(unsigned from_end) {
  const unsigned i = 7 - from_end;
  return {FLASH_BASE + 0x100000u + i * 0x20000u, 0x20000u, i};
}
#else
// F1, G0, L4: two areas of kArea bytes each, the last one ends with the flash the linker script gives the
// program. `index` is the area's first page (L4 with two banks: the page within its bank).
inline Sector sector_at_end(unsigned from_end) {
  uint32_t base = FLASH_BASE + VR_FLASH_SIZE - kArea * (from_end + 1);
  uint32_t first = (base - FLASH_BASE) / FLASH_PAGE_SIZE;
#if defined(VR_STM32_SERIES_L4) || defined(VR_STM32_SERIES_G4)
  if (VR_FLASH_SIZE >= 0x80000 && base >= kBank2) first = (base - kBank2) / FLASH_PAGE_SIZE;   // dual-bank part
#endif
  return {base, kArea, first};
}
#endif

inline uint32_t word_at(uint32_t a) { return *reinterpret_cast<const volatile uint32_t*>(a); }

inline uint32_t checksum(uint32_t head, const uint8_t* p, size_t n, uint32_t h = 2166136261u) {
  for (int k = 0; k < 4; ++k) h = (h ^ ((head >> (8 * k)) & 0xFF)) * 16777619u;   // FNV-1a
  for (size_t k = 0; k < n; ++k) h = (h ^ p[k]) * 16777619u;
  return h;
}

struct Rec {
  uint32_t at, head;
  uint8_t kind, ns_len, key_len;
  uint16_t len;
  const uint8_t* body() const { return reinterpret_cast<const uint8_t*>(at + 8); }
  uint32_t size() const { return (8 + ns_len + key_len + len + kAlign - 1) & ~(kAlign - 1); }
  bool is(const char* ns, const char* key) const {
    size_t a = strlen(ns);
    if (a != ns_len || memcmp(body(), ns, a)) return false;
    if (!key) return true;
    size_t b = strlen(key);
    return b == key_len && !memcmp(body() + a, key, b);
  }
  const uint8_t* data() const { return body() + ns_len + key_len; }
};

#if defined(VR_BACKEND_MCUX)
// Erases the 4 KB sector at `at`, or programs the word w there: write enable, the operation, then read status until the flash is ready.
// The program runs from this flash, which cannot be read meanwhile, so this function is copied to the ITCM, calls nothing outside it
// and keeps interrupts off. It uses the last three sequences of FlexSPI2's look-up table; the boot ROM's own come first.
[[gnu::section("CodeQuickAccess"), gnu::noinline, gnu::long_call]] static bool rt_flash_run(bool program, uint32_t at, uint32_t w) {
  FLEXSPI_Type* f = FLEXSPI2;
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  while ((f->STS0 & 3u) != 3u) {}   // no read of the flash under way
  f->LUTKEY = 0x5AF05AF0u;
  f->LUTCR = FLEXSPI_LUTCR_UNLOCK_MASK;
  f->LUT[4 * 13] = 0x0400u | 0x06u;                                              // command: write enable
  f->LUT[4 * 13 + 1] = 0;
  f->LUT[4 * 14] = 0x0400u | (program ? 0x02u : 0x20u) | (0x0800u | 24u) << 16;   // command, 24-bit address
  f->LUT[4 * 14 + 1] = program ? 0x2000u | 4u : 0;                               // write data
  f->LUT[4 * 15] = 0x0400u | 0x05u | (0x2400u | 4u) << 16;                       // read status
  f->LUT[4 * 15 + 1] = 0;
  f->LUTKEY = 0x5AF05AF0u;
  f->LUTCR = FLEXSPI_LUTCR_LOCK_MASK;
  bool ok = true;
  for (uint32_t step = 0;;) {   // 0: write enable, 1: the operation, 2: status, again and again
    const uint32_t bytes = step == 0 ? 0 : step == 2 ? 1 : program ? 4 : 0;
    f->INTR = FLEXSPI_INTR_IPCMDDONE_MASK | FLEXSPI_INTR_IPCMDGE_MASK | FLEXSPI_INTR_IPCMDERR_MASK;
    f->IPRXFCR = FLEXSPI_IPRXFCR_CLRIPRXF_MASK;
    f->IPTXFCR = FLEXSPI_IPTXFCR_CLRIPTXF_MASK;
    if (step == 1 && program) {
      f->TFDR[0] = w;
      f->INTR = FLEXSPI_INTR_IPTXWE_MASK;   // hand the word over
    }
    f->IPCR0 = at;
    f->IPCR1 = (13 + step) << 16 | bytes;
    f->IPCMD = FLEXSPI_IPCMD_TRG_MASK;
    while (!(f->INTR & (FLEXSPI_INTR_IPCMDDONE_MASK | FLEXSPI_INTR_IPCMDERR_MASK))) {}
    if (f->INTR & (FLEXSPI_INTR_IPCMDERR_MASK | FLEXSPI_INTR_IPCMDGE_MASK)) { ok = false; break; }
    if (step < 2) ++step;
    else if (!(f->RFDR[0] & 1u)) break;
  }
  f->MCR0 = f->MCR0 | FLEXSPI_MCR0_SWRESET_MASK;   // the read buffers hold old bytes
  while (f->MCR0 & FLEXSPI_MCR0_SWRESET_MASK) {}
  __DSB();
  __ISB();
  __set_PRIMASK(primask);
  return ok;
}
inline bool rt_flash(bool program, uint32_t at, uint32_t w) {
  const bool ok = rt_flash_run(program, at - FLASH_BASE, w);
  if (SCB->CCR & SCB_CCR_DC_Msk) SCB_InvalidateDCache_by_Addr(reinterpret_cast<uint32_t*>(at & ~31u), program ? 32 : 4096);
  return ok;
}
#endif

// H7: while one lives, a read that fails its ECC gives wrong bytes (the checksum refuses them) instead of a bus fault. Nothing elsewhere.
struct EccGuard {
#if defined(VR_STM32_SERIES_H7)
  EccGuard() {
    __set_FAULTMASK(1);
    SCB->CCR = SCB->CCR | SCB_CCR_BFHFNMIGN_Msk;
    __DSB();
  }
  ~EccGuard() {
    __DSB();
    __HAL_FLASH_CLEAR_FLAG_BANK2(FLASH_FLAG_ALL_ERRORS_BANK2);   // else the next write reports the old error
    SCB->CFSR = SCB_CFSR_BUSFAULTSR_Msk;
    SCB->CCR = SCB->CCR & ~SCB_CCR_BFHFNMIGN_Msk;
    __set_FAULTMASK(0);
  }
  EccGuard(const EccGuard&) = delete;
#else
  EccGuard() {}
#endif
};

struct Store {
  Sector a, b;
  Sector* active = nullptr;
  uint32_t seq = 0, free_at = 0;
  bool dirty = false;    // bytes after the last record are not erased (a torn write): compact first
  bool ready = false;

  // Calls fn(rec) for each intact record of the sector; returns where the free space starts.
  template <class F>
  uint32_t scan(const Sector& s, F&& fn, bool* torn = nullptr) const {
    uint32_t p = s.base + kHead, end = s.base + s.size;
    while (p + 8 <= end) {
      uint32_t head = word_at(p);
      if (head == 0xFFFFFFFFu) break;
      Rec r{p, head, uint8_t((head >> 22) & 3), uint8_t((head >> 18) & 15), uint8_t((head >> 14) & 15),
            uint16_t(head & 0x3FFF)};
      if ((head >> 24) != kTag || r.size() > end - p) {   // not a record header: stop, rest unusable
        if (torn) *torn = true;
        return p;
      }
      if (word_at(p + 4) == checksum(head, r.body(), r.ns_len + r.key_len + r.len)) fn(r);
      p += r.size();
    }
    for (uint32_t q = p; q < end; q += 4)
      if (word_at(q) != 0xFFFFFFFFu) {
        if (torn) *torn = true;
        break;
      }
    return p;
  }

  bool open() {
    if (ready) return true;
    a = sector_at_end(1);
    b = sector_at_end(0);
#if defined(VR_BACKEND_MCUX)
    uint32_t image_end = uint32_t(&__DATA_END);
#else
    uint32_t image_end = uint32_t(&_sidata) + (uint32_t(&_edata) - uint32_t(&_sdata));
#endif
    if (image_end > a.base) {
      log::error("settings: the firmware (ends at 0x%08x) reaches the settings sectors at 0x%08x", unsigned(image_end),
                 unsigned(a.base));
      return false;
    }
    Sector* best = nullptr;
    {
      EccGuard guard;
      for (Sector* s : {&a, &b})
        if (word_at(s->base) == kMagic && (!best || word_at(s->base + 4) > seq)) {
          best = s;
          seq = word_at(s->base + 4);
        }
    }
    if (!best) {   // first use (or both sectors torn): start on A
      if (!erase(a) || !program_header(a.base, 1)) return false;
      best = &a;
      seq = 1;
    }
    active = best;
    bool torn = false;
    {
      EccGuard guard;
      free_at = scan(*active, [](const Rec&) {}, &torn);
    }
    dirty = torn;
#if defined(VR_STM32_SERIES_H7)
    if (dirty && compact() != Err::Ok) return false;   // the torn end may not be read again without the guard
#endif
    ready = true;
    return true;
  }

#if defined(VR_BACKEND_NRF52)
  static void nvmc(uint32_t mode) {
    NRF_NVMC->CONFIG = mode;
    while (!NRF_NVMC->READY) {}
  }
  static bool erase(const Sector& s) {   // 85 ms a page, the CPU stands still
    nvmc(NVMC_CONFIG_WEN_Een);
    for (uint32_t p = s.base; p < s.base + s.size; p += FLASH_PAGE_SIZE) {
      NRF_NVMC->ERASEPAGE = p;
      while (!NRF_NVMC->READY) {}
    }
    nvmc(NVMC_CONFIG_WEN_Ren);
    return true;
  }
  static bool program_unit(uint32_t at, const uint8_t* p) {
    uint32_t w;
    memcpy(&w, p, 4);
    nvmc(NVMC_CONFIG_WEN_Wen);
    *reinterpret_cast<volatile uint32_t*>(at) = w;
    while (!NRF_NVMC->READY) {}
    nvmc(NVMC_CONFIG_WEN_Ren);
    return word_at(at) == w;
  }
#elif defined(VR_BACKEND_MCUX)
  static bool erase(const Sector& s) {   // about 45 ms a sector (400 ms at most), interrupts off
    bool ok = true;
    for (uint32_t p = s.base; ok && p < s.base + s.size; p += FLASH_PAGE_SIZE) ok = rt_flash(false, p, 0);
    if (!ok) log::error("settings: erasing flash at 0x%08x failed", unsigned(s.base));
    return ok;
  }
  static bool program_unit(uint32_t at, const uint8_t* p) {
    uint32_t w;
    memcpy(&w, p, 4);
    return rt_flash(true, at, w) && word_at(at) == w;
  }
#elif defined(VR_BACKEND_NUMICRO)
  static bool erase(const Sector& s) {   // 20 ms a page, interrupts off
    bool ok = true;
    for (uint32_t p = s.base; ok && p < s.base + s.size; p += FLASH_PAGE_SIZE) ok = numicro_flash(false, p, 0);
    if (!ok) log::error("settings: erasing flash at 0x%08x failed", unsigned(s.base));
    return ok;
  }
  static bool program_unit(uint32_t at, const uint8_t* p) {
    uint32_t w;
    memcpy(&w, p, 4);
    return numicro_flash(true, at, w) && word_at(at) == w;
  }
#elif defined(VR_BACKEND_SAMD21)
  static bool erase(const Sector& s) {   // 6 ms a row, interrupts off
    bool ok = true;
    for (uint32_t p = s.base; ok && p < s.base + s.size; p += FLASH_PAGE_SIZE) ok = samd21_flash(p, nullptr);
    if (!ok) log::error("settings: erasing flash at 0x%08x failed", unsigned(s.base));
    return ok;
  }
  static bool program_unit(uint32_t at, const uint8_t* p) {   // 2.5 ms
    return samd21_flash(at, p) && memcmp(reinterpret_cast<const void*>(at), p, kAlign) == 0;
  }
#else
  // F7, H7: the data cache, if the application turned it on, still holds the old bytes.
  static void drop_cache([[maybe_unused]] uint32_t at, [[maybe_unused]] uint32_t n) {
#if defined(VR_STM32_SERIES_F7) || defined(VR_STM32_SERIES_H7)
    if (SCB->CCR & SCB_CCR_DC_Msk) SCB_InvalidateDCache_by_Addr(reinterpret_cast<uint32_t*>(at & ~31u), int32_t(n + (at & 31u)));
#endif
  }
  static bool erase(const Sector& s) {
    FLASH_EraseInitTypeDef e = {};
    uint32_t bad = 0;
#if defined(VR_STM32_SERIES_F4) || defined(VR_STM32_SERIES_F7) || defined(VR_STM32_SERIES_H7)
    e.TypeErase = FLASH_TYPEERASE_SECTORS;
#if defined(VR_STM32_SERIES_H7)
    e.Banks = FLASH_BANK_2;
#endif
    e.Sector = s.index;
    e.NbSectors = 1;
    e.VoltageRange = FLASH_VOLTAGE_RANGE_3;
#elif defined(VR_STM32_SERIES_F1)
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    e.Banks = FLASH_BANK_1;
    e.PageAddress = s.base;
    e.NbPages = s.size / FLASH_PAGE_SIZE;
#else   // G0, L4
    e.TypeErase = FLASH_TYPEERASE_PAGES;
#if defined(FLASH_BANK_2) && (defined(VR_STM32_SERIES_L4) || defined(VR_STM32_SERIES_G4))   // the L43x has one bank
    e.Banks = VR_FLASH_SIZE >= 0x80000 && s.base >= kBank2 ? FLASH_BANK_2 : FLASH_BANK_1;
#elif defined(FLASH_BANK_1)
    e.Banks = FLASH_BANK_1;
#endif
    e.Page = s.index;
    e.NbPages = s.size / FLASH_PAGE_SIZE;
#endif
    HAL_FLASH_Unlock();
    bool ok = HAL_FLASHEx_Erase(&e, &bad) == HAL_OK;
    HAL_FLASH_Lock();
    drop_cache(s.base, s.size);
    if (!ok) log::error("settings: erasing flash at 0x%08x failed", unsigned(s.base));
    return ok;
  }
  // Programs one unit (kAlign bytes, little endian) at an address aligned to it. Each unit is written once.
  static bool program_unit(uint32_t at, const uint8_t* p) {
    HAL_FLASH_Unlock();
    bool ok;
#if defined(VR_STM32_SERIES_F4) || defined(VR_STM32_SERIES_F7)
    uint32_t w;
    memcpy(&w, p, 4);
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, at, w) == HAL_OK;
#elif defined(VR_STM32_SERIES_F1)
    uint16_t h[2];
    memcpy(h, p, 4);
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, at, h[0]) == HAL_OK &&
         HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, at + 2, h[1]) == HAL_OK;
#elif defined(VR_STM32_SERIES_H7)
    uint32_t w[kAlign / 4];   // aligned; the HAL reads it by address
    memcpy(w, p, sizeof w);
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, at, uint32_t(w)) == HAL_OK;
#else
    uint64_t d;
    memcpy(&d, p, 8);
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, at, d) == HAL_OK;
#endif
    HAL_FLASH_Lock();
    drop_cache(at, kAlign);
    return ok;
  }
#endif
  static bool program(uint32_t at, uint32_t w) {   // a 4-byte value inside a unit that is otherwise erased
    uint8_t u[kAlign];
    memset(u, 0xFF, sizeof u);
    memcpy(u, &w, 4);
    return program_unit(at, u);
  }
  // Sector header [magic][sequence]; the magic is what makes a sector valid, so it goes last (or, where one unit
  // holds both words, they land together).
  static bool program_header(uint32_t base, uint32_t seq) {
    uint8_t u[kHead];
    memset(u, 0xFF, sizeof u);
    memcpy(u, &kMagic, 4);
    memcpy(u + 4, &seq, 4);
    if (kAlign >= 8) return program_unit(base, u);
    return program(base + 4, seq) && program(base, kMagic);
  }
  // Writes n bytes (a multiple of kAlign) from p to an aligned address.
  static bool program_bytes(uint32_t at, const uint8_t* p, size_t n) {
    for (size_t k = 0; k < n; k += kAlign)
      if (!program_unit(at + k, p + k)) return false;
    return true;
  }

  // Appends one record (ns, key, data); compacts first when it does not fit. No copy of the data is made:
  // the words are assembled from the three parts as they are programmed.
  Err append(uint8_t kind, const char* ns, const char* key, const void* data, size_t n) {
    if (n > kMaxData) return Err::Invalid;
    const uint8_t* part[3] = {reinterpret_cast<const uint8_t*>(ns), reinterpret_cast<const uint8_t*>(key),
                              static_cast<const uint8_t*>(data)};
    size_t len[3] = {strlen(ns), key ? strlen(key) : 0, n};
    size_t blen = len[0] + len[1] + len[2];
    uint32_t head = (kTag << 24) | (uint32_t(kind) << 22) | (uint32_t(len[0]) << 18) | (uint32_t(len[1]) << 14) |
                    uint32_t(n);
    uint32_t sum = 2166136261u;
    sum = checksum(head, part[0], len[0], sum);
    for (int k = 1; k < 3; ++k)
      for (size_t i = 0; i < len[k]; ++i) sum = (sum ^ part[k][i]) * 16777619u;
    uint32_t need = (8 + blen + kAlign - 1) & ~(kAlign - 1);
    if (dirty || free_at + need > active->base + active->size) {
      if (Err e = compact(); e != Err::Ok) return e;
      if (free_at + need > active->base + active->size) return Err::Busy;   // full of live values
    }
    uint32_t at = free_at;
    free_at += need;   // taken even if the write fails half way: never program a word twice
    uint8_t unit[kAlign], first[8];   // staging: a unit is programmed when it is complete
    memcpy(first, &head, 4);
    memcpy(first + 4, &sum, 4);
    memset(unit, 0xFF, sizeof unit);
    uint32_t q = at;
    unsigned fill = 0;
    bool ok = true;
    auto put = [&](const uint8_t* from, size_t count) {
      for (size_t i = 0; i < count && ok; ++i) {
        unit[fill] = from[i];
        if (++fill == kAlign) {
          ok = program_unit(q, unit);
          q += kAlign;
          memset(unit, 0xFF, sizeof unit);
          fill = 0;
        }
      }
    };
    put(first, sizeof first);
    for (int k = 0; k < 3; ++k) put(part[k], len[k]);
    if (ok && fill) ok = program_unit(q, unit);
    if (!ok) {
      dirty = true;
      return Err::Busy;
    }
    return Err::Ok;
  }

  // Finds the current record of (ns, key): the last one, unless erased after it.
  bool find(const char* ns, const char* key, Rec* out) const {
    bool found = false;
    scan(*active, [&](const Rec& r) {
      if (r.kind == kGoneAll && r.is(ns, nullptr)) found = false;
      else if (r.is(ns, key)) {
        found = r.kind != kGone;
        if (found) *out = r;
      }
    });
    return found;
  }

  // Copies the live records into the other sector, then makes it the active one. One pass finds the last
  // record of each key (up to kMaxKeys keys), a second one copies those still set.
  Err compact() {
    static Rec latest[kMaxKeys];
    static bool live[kMaxKeys];
    unsigned keys = 0;
    bool too_many = false;
    auto newest = [&](const Rec& r) {
      char ns[16] = {};
      memcpy(ns, r.body(), r.ns_len);
      if (r.kind == kGoneAll) {
        for (unsigned k = 0; k < keys; ++k)
          if (latest[k].is(ns, nullptr)) live[k] = false;
        return;
      }
      char key[16] = {};
      memcpy(key, r.body() + r.ns_len, r.key_len);
      unsigned k = 0;
      while (k < keys && !latest[k].is(ns, key)) ++k;
      if (k == keys) {
        if (keys == kMaxKeys) {
          too_many = true;
          return;
        }
        ++keys;
      }
      latest[k] = r;
      live[k] = r.kind < kGone;
    };
    {
      EccGuard guard;
      scan(*active, newest);
    }
    if (too_many) {
      log::error("settings: more than %u keys; the store cannot be compacted", unsigned(kMaxKeys));
      return Err::Busy;
    }
    Sector* to = active == &a ? &b : &a;
    if (!erase(*to)) return Err::Busy;
    uint32_t p = to->base + kHead;
    for (unsigned k = 0; k < keys; ++k) {
      if (!live[k]) continue;
      if (!program_bytes(p, reinterpret_cast<const uint8_t*>(latest[k].at), latest[k].size())) {
        log::error("settings: copying to flash sector %u failed", unsigned(to->index));
        return Err::Busy;
      }
      p += latest[k].size();
    }
    if (!program_header(to->base, seq + 1)) return Err::Busy;
    active = to;   // the other one keeps its old records until its turn: a lower sequence number loses, and a second erase would halve its life
    ++seq;
    free_at = p;
    dirty = false;
    return Err::Ok;
  }
};

inline Store& store() {
  static Store s;
  return s;
}

}  // namespace stm32_settings

inline Err settings_put(void*&, const char* ns, const char* key, uint8_t kind, const void* data, size_t n) {
  auto& s = stm32_settings::store();
  if (!s.open()) return Err::Busy;
  return s.append(kind, ns, key, data, n);
}

inline size_t settings_read(void*&, const char* ns, const char* key, uint8_t kind, void* out, size_t cap) {
  auto& s = stm32_settings::store();
  stm32_settings::Rec r{};
  if (!s.open() || !s.find(ns, key, &r) || r.kind != kind) return 0;
  if (out && r.len <= cap) memcpy(out, r.data(), r.len);
  return r.len;
}

inline Err settings_erase(void*&, const char* ns, const char* key) {
  auto& s = stm32_settings::store();
  if (!s.open()) return Err::Busy;
  return s.append(key ? stm32_settings::kGone : stm32_settings::kGoneAll, ns, key, nullptr, 0);
}

}  // namespace verino::detail
