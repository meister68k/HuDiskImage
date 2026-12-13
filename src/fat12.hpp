//
// HuDiskImage - fat12.hpp
//
// FAT12/FAT16エントリの操作、クラスタ割当て、チェーン検査を実装する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <optional>
#include <vector>

#include "layout.hpp"
#include "types.hpp"

namespace hudisk {

class DiskImage;

// FAT12/FAT16のクラスタ割当てとチェーン操作。形式差はVolumeLayoutで受け取る。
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
