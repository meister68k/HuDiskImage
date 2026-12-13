//
// disk_image.cpp
//
// イメージファイルの読込み、境界検査付きバイト操作、変更内容の保存を行う。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "disk_image.hpp"

#include <algorithm>
#include <fstream>
#include <ios>
#include <limits>
#include <string>

#include "encoding.hpp"
#include "error.hpp"
#include "layout.hpp"

namespace hudisk {

// イメージ全体をメモリに保持し、範囲検査付きのバイト操作を提供する。
DiskImage::DiskImage(const std::string& path_utf8, bool variable_size) : path_(path_utf8) {
  std::ifstream input(encoding::path_from_utf8(path_), std::ios::binary);
  if (!input) {
    throw Error("cannot open image: " + path_);
  }

  input.seekg(0, std::ios::end);
  const std::streamoff size = input.tellg();
  if (size <= 0 || size > static_cast<std::streamoff>(std::numeric_limits<u32>::max())) {
    throw Error("invalid image size");
  }
  if (!variable_size && size != static_cast<std::streamoff>(layout::IMAGE_SIZE)) {
    throw Error("invalid image size: " +
                std::to_string(static_cast<std::streamsize>(size)));
  }

  input.seekg(0, std::ios::beg);
  data_.resize(static_cast<usize>(size));
  input.read(reinterpret_cast<char*>(data_.data()),
             static_cast<std::streamsize>(data_.size()));
  if (!input) {
    throw Error("invalid image size");
  }
}

std::span<const u8> DiskImage::bytes(u32 offset, u32 length) const {
  // 加算による範囲判定のオーバーフローを避けて読み出し範囲を確認する。
  if (offset > data_.size() || length > data_.size() - offset) {
    throw Error("image read out of range");
  }
  return std::span<const u8>(data_.data() + offset, length);
}

u8 DiskImage::byte(u32 offset) const {
  if (offset >= data_.size()) {
    throw Error("image read out of range");
  }
  return data_[offset];
}

u16 DiskImage::u16_at(u32 offset) const {
  // 共通の補助読出しはリトルエンディアンとし、別形式は個別に変換する。
  (void)bytes(offset, 2);
  return static_cast<u16>(static_cast<u16>(data_[offset]) |
                          static_cast<u16>(static_cast<u16>(data_[offset + 1]) << 8));
}

u32 DiskImage::u32_at(u32 offset) const {
  (void)bytes(offset, 4);
  return static_cast<u32>(data_[offset]) |
         (static_cast<u32>(data_[offset + 1]) << 8) |
         (static_cast<u32>(data_[offset + 2]) << 16) |
         (static_cast<u32>(data_[offset + 3]) << 24);
}

void DiskImage::write_bytes(u32 offset, std::span<const u8> data) {
  if (offset > data_.size() || data.size() > data_.size() - offset) {
    throw Error("image write out of range");
  }
  std::copy(data.begin(), data.end(), data_.begin() + offset);
  dirty_ = true;
}

void DiskImage::set_byte(u32 offset, u8 value) {
  if (offset >= data_.size()) {
    throw Error("image write out of range");
  }
  data_[offset] = value;
  dirty_ = true;
}

void DiskImage::set_u16(u32 offset, u16 value) {
  (void)bytes(offset, 2);
  data_[offset] = static_cast<u8>(value & 0xFF);
  data_[offset + 1] = static_cast<u8>((value >> 8) & 0xFF);
  dirty_ = true;
}

void DiskImage::set_u32(u32 offset, u32 value) {
  (void)bytes(offset, 4);
  data_[offset] = static_cast<u8>(value & 0xFF);
  data_[offset + 1] = static_cast<u8>((value >> 8) & 0xFF);
  data_[offset + 2] = static_cast<u8>((value >> 16) & 0xFF);
  data_[offset + 3] = static_cast<u8>((value >> 24) & 0xFF);
  dirty_ = true;
}

void DiskImage::fill(u32 offset, u32 length, u8 value) {
  (void)bytes(offset, length);
  std::fill(data_.begin() + offset, data_.begin() + offset + length, value);
  dirty_ = true;
}

void DiskImage::copy(u32 source_offset, u32 dest_offset, u32 length) {
  // コピー元とコピー先を先に検査し、範囲外アクセスを防ぐ。
  (void)bytes(source_offset, length);
  (void)bytes(dest_offset, length);
  std::copy(data_.begin() + source_offset,
            data_.begin() + source_offset + length,
            data_.begin() + dest_offset);
  dirty_ = true;
}

void DiskImage::save() {
  // 変更があった場合だけ、読み込んだイメージ全体を元のパスへ書き戻す。
  if (!dirty_) {
    return;
  }

  std::ofstream output(encoding::path_from_utf8(path_),
                       std::ios::binary | std::ios::trunc);
  if (!output) {
    throw Error("cannot write image: " + path_);
  }

  output.write(reinterpret_cast<const char*>(data_.data()),
               static_cast<std::streamsize>(data_.size()));
  if (!output) {
    throw Error("cannot write image: " + path_);
  }
  dirty_ = false;
}

}  // namespace hudisk
