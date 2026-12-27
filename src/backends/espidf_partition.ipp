// vr::Partition on ESP-IDF (esp_partition), included by verino_partition.h only. Apache-2.0.
#pragma once
#include "esp_err.h"
#include "esp_partition.h"

namespace verino {
namespace detail {
inline const esp_partition_t* partition_of(const void* p) { return static_cast<const esp_partition_t*>(p); }
inline Err partition_err(const char* what, const char* name, esp_err_t e) {
  if (e == ESP_OK) return Err::Ok;
  log::error("partition %s: %s failed (%s)", name, what, esp_err_to_name(e));
  return e == ESP_ERR_INVALID_ARG || e == ESP_ERR_INVALID_SIZE ? Err::Invalid : Err::Busy;
}
}  // namespace detail

inline Err Partition::begin() {
  if (part_) return Err::Ok;
  // data partitions only: an app partition belongs to the bootloader and the update
  const esp_partition_t* p = name_ ? esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, name_) : nullptr;
  if (!p) {
    log::error("partition %s: no such data partition in the partition table", name_ ? name_ : "(no name)");
    return Err::Invalid;
  }
  size_ = p->size;
  sector_ = p->erase_size;
  write_ = p->encrypted ? 16 : 1;
  part_ = p;
  return Err::Ok;
}
inline Err Partition::read(size_t offset, void* out, size_t n) {
  if (Err e = begin(); e != Err::Ok) return e;
  if (!inside(offset, n) || (n && !out)) return Err::Invalid;
  return n ? detail::partition_err("read", name_, esp_partition_read(detail::partition_of(part_), offset, out, n)) : Err::Ok;
}
inline Err Partition::write(size_t offset, const void* data, size_t n) {
  if (Err e = begin(); e != Err::Ok) return e;
  if (!inside(offset, n) || (n && !data) || offset % write_ || n % write_) return Err::Invalid;
  return n ? detail::partition_err("write", name_, esp_partition_write(detail::partition_of(part_), offset, data, n)) : Err::Ok;
}
inline Err Partition::erase(size_t offset, size_t n) {
  if (Err e = begin(); e != Err::Ok) return e;
  if (!inside(offset, n) || offset % sector_ || n % sector_) return Err::Invalid;
  return n ? detail::partition_err("erase", name_, esp_partition_erase_range(detail::partition_of(part_), offset, n)) : Err::Ok;
}

}  // namespace verino
