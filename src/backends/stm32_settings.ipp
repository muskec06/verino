// vr::Settings on STM32F4 (plan C-16b), included by verino_settings.h only. Apache-2.0.
//
// A log-structured store in the last two flash sectors (F401/F411/F446: 2 x 128 KB at the end of flash).
// Every set() appends a record; the last record of a key wins; erase() appends a tombstone. When the active
// sector is full, the live records are copied to the other sector, whose header is written last, then the old
// one is erased. Power loss: a record carries a checksum and is ignored when torn; a sector without its
// header (a copy that did not finish) is never active, so the old sector still holds every value.
//
//   sector: [magic "VRS1"][sequence] records...
//   record: [tag 0x5A | kind | ns len | key len | data len][checksum] ns key data, padded to 4 bytes
//
// Erasing a 128 KB sector takes 1..2 s on the chip, with the CPU stalled while it runs from flash: it only
// happens when a sector fills up. The firmware must end below the store (checked: Err::Busy and a log line).
// Limits: values up to 1 KB, 64 keys over all namespaces.
#pragma once
#include <cstring>

#include "vr_hal.h"

#if !defined(STM32F4)
#error "vr::Settings on STM32 covers the F4 family so far (C-16b); other series need their page layout"
#endif

extern "C" uint32_t _sidata, _sdata, _edata;   // end of the firmware image (STM32Cube linker scripts)

namespace verino::detail {
namespace stm32_settings {

constexpr uint32_t kMagic = 0x31535256;   // "VRS1"
constexpr uint32_t kTag = 0x5A;
constexpr uint8_t kValue = 0, kString = 1, kGone = 2, kGoneAll = 3;
constexpr size_t kMaxData = 1024;
constexpr unsigned kMaxKeys = 64;   // distinct keys over all namespaces (compaction table)

struct Sector { uint32_t base, size, index; };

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
  uint32_t size() const { return 8 + ((ns_len + key_len + len + 3u) & ~3u); }
  bool is(const char* ns, const char* key) const {
    size_t a = strlen(ns);
    if (a != ns_len || memcmp(body(), ns, a)) return false;
    if (!key) return true;
    size_t b = strlen(key);
    return b == key_len && !memcmp(body() + a, key, b);
  }
  const uint8_t* data() const { return body() + ns_len + key_len; }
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
    uint32_t p = s.base + 8, end = s.base + s.size;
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
    uint32_t image_end = uint32_t(&_sidata) + (uint32_t(&_edata) - uint32_t(&_sdata));
    if (image_end > a.base) {
      log::error("settings: the firmware (ends at 0x%08x) reaches the settings sectors at 0x%08x", unsigned(image_end),
                 unsigned(a.base));
      return false;
    }
    Sector* best = nullptr;
    for (Sector* s : {&a, &b})
      if (word_at(s->base) == kMagic && (!best || word_at(s->base + 4) > seq)) {
        best = s;
        seq = word_at(s->base + 4);
      }
    if (!best) {   // first use (or both sectors torn): start on A
      if (!erase(a) || !program(a.base + 4, 1) || !program(a.base, kMagic)) return false;
      best = &a;
      seq = 1;
    }
    active = best;
    bool torn = false;
    free_at = scan(*active, [](const Rec&) {}, &torn);
    dirty = torn;
    ready = true;
    return true;
  }

  static bool erase(const Sector& s) {
    FLASH_EraseInitTypeDef e = {};
    e.TypeErase = FLASH_TYPEERASE_SECTORS;
    e.Sector = s.index;
    e.NbSectors = 1;
    e.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    uint32_t bad = 0;
    HAL_FLASH_Unlock();
    bool ok = HAL_FLASHEx_Erase(&e, &bad) == HAL_OK;
    HAL_FLASH_Lock();
    if (!ok) log::error("settings: erasing flash sector %u failed", unsigned(s.index));
    return ok;
  }
  static bool program(uint32_t at, uint32_t w) {
    HAL_FLASH_Unlock();
    bool ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, at, w) == HAL_OK;
    HAL_FLASH_Lock();
    return ok;
  }
  static bool program_bytes(uint32_t at, const uint8_t* p, size_t n) {   // n padded with 0xFF to words
    for (size_t k = 0; k < n; k += 4) {
      uint32_t w = 0xFFFFFFFFu;
      memcpy(&w, p + k, n - k < 4 ? n - k : 4);
      if (!program(at + k, w)) return false;
    }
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
    uint32_t need = 8 + ((blen + 3) & ~3u);
    if (dirty || free_at + need > active->base + active->size) {
      if (Err e = compact(); e != Err::Ok) return e;
      if (free_at + need > active->base + active->size) return Err::Busy;   // full of live values
    }
    uint32_t at = free_at;
    free_at += need;   // taken even if the write fails half way: never program a word twice
    bool ok = program(at, head) && program(at + 4, sum);
    uint32_t w = 0xFFFFFFFFu, q = at + 8;
    unsigned fill = 0;
    for (int k = 0; k < 3 && ok; ++k)
      for (size_t i = 0; i < len[k] && ok; ++i) {
        w = (w & ~(0xFFu << (8 * fill))) | (uint32_t(part[k][i]) << (8 * fill));
        if (++fill == 4) {
          ok = program(q, w);
          q += 4;
          w = 0xFFFFFFFFu;
          fill = 0;
        }
      }
    if (ok && fill) ok = program(q, w);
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
    scan(*active, [&](const Rec& r) {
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
    });
    if (too_many) {
      log::error("settings: more than %u keys; the store cannot be compacted", unsigned(kMaxKeys));
      return Err::Busy;
    }
    Sector* to = active == &a ? &b : &a;
    if (!erase(*to)) return Err::Busy;
    uint32_t p = to->base + 8;
    for (unsigned k = 0; k < keys; ++k) {
      if (!live[k]) continue;
      if (!program_bytes(p, reinterpret_cast<const uint8_t*>(latest[k].at), latest[k].size())) {
        log::error("settings: copying to flash sector %u failed", unsigned(to->index));
        return Err::Busy;
      }
      p += latest[k].size();
    }
    if (!program(to->base + 4, seq + 1) || !program(to->base, kMagic)) return Err::Busy;
    Sector* old = active;
    active = to;
    ++seq;
    free_at = p;
    dirty = false;
    erase(*old);   // not needed for correctness: a lower sequence number loses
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
