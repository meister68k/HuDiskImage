//
// HuDiskImage - disk_image.hpp
//
// イメージファイルの読込み、境界検査付きバイト操作、変更内容の保存を行う。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <span>
#include <string>
#include <utility>
#include <vector>

#include "types.hpp"

namespace hudisk {

// ディスク全体を保持し、範囲検査付きアクセス、変更の巻戻し、保存を提供する。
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

  // 操作中の例外時に内容とdirty状態を開始時点へ戻す。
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
