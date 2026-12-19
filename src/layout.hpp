//
// HuDiskImage - layout.hpp
//
// ディスク上のデータ配置
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include "types.hpp"

namespace hudisk::layout {

// 固定XDFフロッピーの幾何とFAT配置。
inline constexpr u32 SECTOR_SIZE  = 1024;
inline constexpr u32 SECTOR_COUNT = 1232;
inline constexpr u32 IMAGE_SIZE   = 1'261'568;
inline constexpr u32 IPL_SIZE     = 1024;

inline constexpr u32 FAT1_START   = 1;
inline constexpr u32 FAT2_START   = 3;
inline constexpr u32 FAT_SECTORS  = 2;
inline constexpr u32 ROOT_START   = 5;
inline constexpr u32 ROOT_SECTORS = 6;
inline constexpr u32 ROOT_ENTRIES = 192;
inline constexpr u32 DATA_START   = 11;
inline constexpr u32 ENTRY_SIZE   = 32;

inline constexpr u16 FIRST_CLUSTER = 2;
inline constexpr u16 MAX_CLUSTER   = 1222;
inline constexpr u16 FAT_END_MIN   = 0xFF8;
inline constexpr u16 FAT_CHAIN_MAX = 0xFF6;
inline constexpr u16 FAT_END       = 0xFFF;
inline constexpr u32 HDD_RECORD_SIZE = 256;
inline constexpr u32 HDD_MAX_RECORDS = 0x27930;
inline constexpr u32 HDD_PARTITION_TABLE_OFFSET = 1024;
inline constexpr u32 HDD_PARTITION_COUNT = 15;
inline constexpr u32 HDD_PARTITION_TABLE_SIZE = 256;
inline constexpr u32 HDD_ROOT_ENTRIES_MAX = 512;
inline constexpr u32 FAT16_END = 0xFFFF;
inline constexpr u16 FAT16_END_MIN = 0xFFF8;
inline constexpr u16 FAT16_BAD = 0xFFF7;
inline constexpr u16 FAT16_CHAIN_MAX = 0xFFF6;

struct VolumeLayout {
  // パーティション先頭から見た各領域の配置。partition_offsetはイメージ内の絶対位置。
  u32 partition_offset = 0;
  u32 sector_size = SECTOR_SIZE;
  u32 sector_count = SECTOR_COUNT;
  u32 sectors_per_cluster = 1;
  u32 fat1_sector = FAT1_START;
  u32 fat2_sector = FAT2_START;
  u32 fat_sectors = FAT_SECTORS;
  u32 root_sector = ROOT_START;
  u32 root_sectors = ROOT_SECTORS;
  u32 root_entries = ROOT_ENTRIES;
  u32 data_sector = DATA_START;
  u32 max_cluster = MAX_CLUSTER;
  bool fat16 = false;
  // Human68k FAT16だけがビッグエンディアン。PC-98とFDはリトルエンディアン。
  bool fat16_big_endian = false;
};

inline VolumeLayout floppy_volume() { return {}; }

}  // namespace hudisk::layout

namespace hudisk {
using VolumeLayout = layout::VolumeLayout;
}  // namespace hudisk
