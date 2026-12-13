//
// HuDiskImage - directory.hpp
//
// FATディレクトリのスロット走査、名前検索、追加、削除を担当する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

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

// FAT上の固定ルート領域とサブディレクトリをスロット列として操作する。
class Directory {
 public:
  Directory(DiskImage& disk, Fat12& fat, const NameCodec& codec,
            VolumeLayout volume = layout::floppy_volume());

  // 指定ディレクトリの生きたエントリを順に返す。クラスタ0はルート。
  std::vector<DirEntry> entries(u16 dir_cluster) const;
  std::optional<DirEntry> find(u16 dir_cluster, const std::string& name) const;

  // 空きスロットへ追加し、サブディレクトリが満杯ならFATチェーンを延長する。
  u32 add(u16 dir_cluster, const NameStruct& structure, u8 attr,
          u16 cluster, u32 size,
          std::optional<FatTimestamp> timestamp = std::nullopt);
  void update(u32 offset, u8 attr, u16 cluster, u32 size,
              FatTimestamp timestamp);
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
