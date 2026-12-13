#pragma once

#include <optional>
#include <vector>

#include "layout.hpp"
#include "types.hpp"

namespace hudisk {

class DiskImage;

class Fat12 {
 public:
  explicit Fat12(DiskImage& disk, VolumeLayout volume = layout::floppy_volume());

  u16 read(u16 cluster) const;
  void write(u16 cluster, u16 value);

  bool valid(u16 cluster) const;
  bool chain_end(u16 value) const;
  bool continues(u16 value) const;

  std::vector<u16> alloc(u32 count);
  void free_chain(u16 start_cluster);
  std::vector<u16> chain(u16 start_cluster, std::optional<u32> limit = std::nullopt) const;
  u16 last(u16 start_cluster) const;

  void sync();

 private:
  u32 fat_offset(u32 sector, u16 cluster) const;
  u16 end_value() const;

  DiskImage& disk_;
  VolumeLayout volume_;
};

}  // namespace hudisk
