#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dir_entry.hpp"
#include "name_codec.hpp"
#include "layout.hpp"
#include "types.hpp"

namespace hudisk {

class DiskImage;
class Fat12;

class Directory {
 public:
  Directory(DiskImage& disk, Fat12& fat, const NameCodec& codec,
            VolumeLayout volume = layout::floppy_volume());

  std::vector<DirEntry> entries(u16 dir_cluster) const;
  std::optional<DirEntry> find(u16 dir_cluster, const std::string& name) const;

  u32 add(u16 dir_cluster, const NameStruct& structure, u8 attr,
          u16 cluster, u32 size);
  void update(u32 offset, u16 cluster, u32 size);
  void mark_deleted(u32 offset);

  bool empty(u16 dir_cluster) const;

  static u32 cluster_offset(u16 cluster);

 private:
  std::vector<u32> slot_offsets(u16 dir_cluster) const;
  DirEntry decode(u32 offset, std::span<const u8> raw) const;
  u32 volume_cluster_offset(u16 cluster) const;

  DiskImage& disk_;
  Fat12& fat_;
  const NameCodec& codec_;
  VolumeLayout volume_;
};

}  // namespace hudisk
