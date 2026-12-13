#pragma once

#include <span>
#include <string>
#include <utility>
#include <vector>

#include "types.hpp"

namespace hudisk {

class DiskImage {
 public:
  explicit DiskImage(const std::string& path_utf8, bool variable_size = false);

  usize size() const { return data_.size(); }

  std::span<const u8> bytes(u32 offset, u32 length) const;
  u8 byte(u32 offset) const;
  u16 u16_at(u32 offset) const;
  u32 u32_at(u32 offset) const;

  void write_bytes(u32 offset, std::span<const u8> data);
  void set_byte(u32 offset, u8 value);
  void set_u16(u32 offset, u16 value);
  void set_u32(u32 offset, u32 value);
  void fill(u32 offset, u32 length, u8 value);
  void copy(u32 source_offset, u32 dest_offset, u32 length);

  template <typename F>
  void transaction(F&& body) {
    Bytes backup = data_;
    const bool was_dirty = dirty_;
    try {
      body();
    } catch (...) {
      data_ = std::move(backup);
      dirty_ = was_dirty;
      throw;
    }
    dirty_ = true;
  }

  bool dirty() const { return dirty_; }
  void save();

 private:
  std::string path_;
  Bytes data_;
  bool dirty_ = false;
};

}  // namespace hudisk
