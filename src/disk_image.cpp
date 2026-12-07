#include "disk_image.hpp"

#include <algorithm>
#include <fstream>
#include <ios>
#include <string>

#include "encoding.hpp"
#include "error.hpp"
#include "layout.hpp"

namespace hudisk {

DiskImage::DiskImage(const std::string& path_utf8) : path_(path_utf8) {
  std::ifstream input(encoding::path_from_utf8(path_), std::ios::binary);
  if (!input) {
    throw Error("cannot open image: " + path_);
  }

  input.seekg(0, std::ios::end);
  const std::streamoff size = input.tellg();
  if (size != static_cast<std::streamoff>(layout::IMAGE_SIZE)) {
    throw Error("invalid image size: " +
                std::to_string(static_cast<std::streamsize>(size)));
  }

  input.seekg(0, std::ios::beg);
  data_.resize(layout::IMAGE_SIZE);
  input.read(reinterpret_cast<char*>(data_.data()),
             static_cast<std::streamsize>(layout::IMAGE_SIZE));
  if (!input) {
    throw Error("invalid image size");
  }
}

std::span<const u8> DiskImage::bytes(u32 offset, u32 length) const {
  return std::span<const u8>(data_.data() + offset, length);
}

u8 DiskImage::byte(u32 offset) const {
  return data_[offset];
}

u16 DiskImage::u16_at(u32 offset) const {
  return static_cast<u16>(static_cast<u16>(data_[offset]) |
                          static_cast<u16>(static_cast<u16>(data_[offset + 1]) << 8));
}

u32 DiskImage::u32_at(u32 offset) const {
  return static_cast<u32>(data_[offset]) |
         (static_cast<u32>(data_[offset + 1]) << 8) |
         (static_cast<u32>(data_[offset + 2]) << 16) |
         (static_cast<u32>(data_[offset + 3]) << 24);
}

void DiskImage::write_bytes(u32 offset, std::span<const u8> data) {
  std::copy(data.begin(), data.end(), data_.begin() + offset);
  dirty_ = true;
}

void DiskImage::set_byte(u32 offset, u8 value) {
  data_[offset] = value;
  dirty_ = true;
}

void DiskImage::set_u16(u32 offset, u16 value) {
  data_[offset] = static_cast<u8>(value & 0xFF);
  data_[offset + 1] = static_cast<u8>((value >> 8) & 0xFF);
  dirty_ = true;
}

void DiskImage::set_u32(u32 offset, u32 value) {
  data_[offset] = static_cast<u8>(value & 0xFF);
  data_[offset + 1] = static_cast<u8>((value >> 8) & 0xFF);
  data_[offset + 2] = static_cast<u8>((value >> 16) & 0xFF);
  data_[offset + 3] = static_cast<u8>((value >> 24) & 0xFF);
  dirty_ = true;
}

void DiskImage::fill(u32 offset, u32 length, u8 value) {
  std::fill(data_.begin() + offset, data_.begin() + offset + length, value);
  dirty_ = true;
}

void DiskImage::copy(u32 source_offset, u32 dest_offset, u32 length) {
  std::copy(data_.begin() + source_offset,
            data_.begin() + source_offset + length,
            data_.begin() + dest_offset);
  dirty_ = true;
}

void DiskImage::save() {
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
