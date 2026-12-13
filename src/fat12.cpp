//
// HuDiskImage - fat12.cpp
//
// FAT12/FAT16エントリの操作、クラスタ割当て、チェーン検査を実装する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "fat12.hpp"

#include <initializer_list>

#include "disk_image.hpp"
#include "error.hpp"

namespace hudisk {

// FAT12と、Human68k/PC-98でバイト順の異なるFAT16を共通操作する。
Fat12::Fat12(DiskImage& disk, VolumeLayout volume)
    : disk_(disk), volume_(volume) {}

u32 Fat12::fat_offset(u32 sector, u16 cluster) const {
  const u32 base = volume_.partition_offset + sector * volume_.sector_size;
  if (volume_.fat16) {
    return base + static_cast<u32>(cluster) * 2;
  }
  return base + cluster + cluster / 2;
}

u16 Fat12::read(u16 cluster) const {
  const u32 offset = fat_offset(volume_.fat1_sector, cluster);
  const u16 first = disk_.byte(offset);
  const u16 second = disk_.byte(offset + 1);
  if (volume_.fat16) {
    // X68000 FAT16はビッグエンディアン、DOS系FAT16はリトルエンディアン。
    return volume_.fat16_big_endian
               ? static_cast<u16>((first << 8) | second)
               : static_cast<u16>(first | (second << 8));
  }
  if (cluster % 2 == 0) {
    return static_cast<u16>((first | (second << 8)) & 0x0FFF);
  }
  return static_cast<u16>(((first >> 4) | (second << 4)) & 0x0FFF);
}

void Fat12::write(u16 cluster, u16 value) {
  const u32 fat1 = fat_offset(volume_.fat1_sector, cluster);
  const u32 fat2 = fat_offset(volume_.fat2_sector, cluster);
  if (volume_.fat16) {
    // 更新時はFAT1とFAT2の両方に、ボリューム指定のバイト順で書く。
    for (u32 offset : {fat1, fat2}) {
      disk_.set_byte(offset, static_cast<u8>(volume_.fat16_big_endian ? value >> 8 : value));
      disk_.set_byte(offset + 1, static_cast<u8>(volume_.fat16_big_endian ? value : value >> 8));
    }
    return;
  }

  for (u32 offset : {fat1, fat2}) {
    const u16 low = disk_.byte(offset);
    const u16 high = disk_.byte(offset + 1);
    u16 word = static_cast<u16>(low | (high << 8));
    if (cluster % 2 == 0) {
      word = static_cast<u16>((word & 0xF000) | (value & 0x0FFF));
    } else {
      word = static_cast<u16>((word & 0x000F) | ((value & 0x0FFF) << 4));
    }
    disk_.set_byte(offset, static_cast<u8>(word & 0xFF));
    disk_.set_byte(offset + 1, static_cast<u8>((word >> 8) & 0xFF));
  }
}

bool Fat12::valid(u16 cluster) const {
  return cluster >= layout::FIRST_CLUSTER && cluster <= volume_.max_cluster;
}

bool Fat12::chain_end(u16 value) const {
  return volume_.fat16 ? value >= layout::FAT16_END_MIN
                       : value >= layout::FAT_END_MIN;
}

bool Fat12::continues(u16 value) const {
  return value >= layout::FIRST_CLUSTER &&
         value <= (volume_.fat16 ? layout::FAT16_CHAIN_MAX : layout::FAT_CHAIN_MAX);
}

u16 Fat12::end_value() const {
  return volume_.fat16 ? layout::FAT16_END : layout::FAT_END;
}

std::vector<u16> Fat12::alloc(u32 count) {
  if (count == 0) {
    return {};
  }

  // 空きクラスタを必要数集めてから、連鎖と終端値を設定する。
  std::vector<u16> free_clusters;
  for (u32 cluster = layout::FIRST_CLUSTER; cluster <= volume_.max_cluster; ++cluster) {
    if (read(static_cast<u16>(cluster)) == 0) {
      free_clusters.push_back(static_cast<u16>(cluster));
      if (free_clusters.size() == count) {
        break;
      }
    }
  }
  if (free_clusters.size() < count) {
    throw Error("no space on image");
  }

  for (usize index = 0; index + 1 < free_clusters.size(); ++index) {
    write(free_clusters[index], free_clusters[index + 1]);
  }
  write(free_clusters.back(), end_value());
  return free_clusters;
}

void Fat12::free_chain(u16 start_cluster) {
  std::vector<bool> seen(static_cast<usize>(volume_.max_cluster) + 1, false);
  u16 cluster = start_cluster;
  while (valid(cluster) && !seen[cluster]) {
    seen[cluster] = true;
    const u16 next_cluster = read(cluster);
    write(cluster, 0);
    if (!continues(next_cluster)) {
      break;
    }
    cluster = next_cluster;
  }
}

std::vector<u16> Fat12::chain(u16 start_cluster, std::optional<u32> limit) const {
  // ループしたチェーンや、要求サイズに足りないチェーンを検出しながら辿る。
  std::vector<u16> result;
  std::vector<bool> seen(static_cast<usize>(volume_.max_cluster) + 1, false);
  u16 cluster = start_cluster;

  while (valid(cluster)) {
    if (seen[cluster]) {
      throw Error("invalid FAT chain");
    }
    seen[cluster] = true;
    result.push_back(cluster);
    if (limit && result.size() >= *limit) {
      break;
    }
    const u16 next_cluster = read(cluster);
    if (!continues(next_cluster)) {
      if (!chain_end(next_cluster)) {
        throw Error("invalid FAT chain");
      }
      break;
    }
    cluster = next_cluster;
  }

  if (limit && result.size() < *limit) {
    throw Error("invalid FAT chain");
  }
  if (!limit && result.empty()) {
    throw Error("invalid FAT chain");
  }
  return result;
}

u16 Fat12::last(u16 start_cluster) const {
  std::vector<bool> seen(static_cast<usize>(volume_.max_cluster) + 1, false);
  u16 cluster = start_cluster;
  for (;;) {
    if (!valid(cluster) || seen[cluster]) {
      throw Error("invalid FAT chain");
    }
    seen[cluster] = true;
    const u16 next_cluster = read(cluster);
    if (continues(next_cluster)) {
      cluster = next_cluster;
      continue;
    }
    if (!chain_end(next_cluster)) {
      throw Error("invalid FAT chain");
    }
    return cluster;
  }
}

void Fat12::sync() {
  if (volume_.fat2_sector == volume_.fat1_sector) {
    return;
  }
  // FAT1を正本として、変更内容を同じ長さだけFAT2へ複写する。
  const u32 size = volume_.fat_sectors * volume_.sector_size;
  disk_.copy(volume_.partition_offset + volume_.fat1_sector * volume_.sector_size,
             volume_.partition_offset + volume_.fat2_sector * volume_.sector_size,
             size);
}

}  // namespace hudisk
