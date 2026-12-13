//
// HuDiskImage - directory.cpp
//
// FATディレクトリのスロット走査、名前検索、追加、削除を担当する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "directory.hpp"

#include <array>
#include <vector>

#include "disk_image.hpp"
#include "error.hpp"
#include "fat12.hpp"
#include "fat_time.hpp"
#include "layout.hpp"

namespace hudisk {

// ルートディレクトリとサブディレクトリのエントリ位置をFATチェーンから求める。
Directory::Directory(DiskImage& disk, Fat12& fat, const NameCodec& codec,
                     VolumeLayout volume)
    : disk_(disk), fat_(fat), codec_(codec), volume_(volume) {}

u32 Directory::cluster_offset(u16 cluster) {
  return (layout::DATA_START + static_cast<u32>(cluster) - 2) * layout::SECTOR_SIZE;
}

u32 Directory::volume_cluster_offset(u16 cluster) const {
  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  return volume_.partition_offset + volume_.data_sector * volume_.sector_size +
         (static_cast<u32>(cluster) - 2) * cluster_size;
}

std::vector<u32> Directory::slot_offsets(u16 dir_cluster) const {
  // クラスタ0は固定ルート領域、それ以外はディレクトリのクラスタチェーンを指す。
  std::vector<u32> offsets;
  if (dir_cluster == 0) {
    offsets.reserve(volume_.root_entries);
    for (u32 index = 0; index < volume_.root_entries; ++index) {
      offsets.push_back(volume_.partition_offset + volume_.root_sector * volume_.sector_size +
                        index * layout::ENTRY_SIZE);
    }
    return offsets;
  }

  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  const u32 entries_per_cluster = cluster_size / layout::ENTRY_SIZE;
  std::vector<bool> seen(static_cast<usize>(volume_.max_cluster) + 1, false);
  u16 cluster = dir_cluster;
  while (fat_.valid(cluster) && !seen[cluster]) {
    seen[cluster] = true;
    const u32 base = volume_cluster_offset(cluster);
    for (u32 index = 0; index < entries_per_cluster; ++index) {
      offsets.push_back(base + index * layout::ENTRY_SIZE);
    }
    const u16 next_cluster = fat_.read(cluster);
    if (!fat_.continues(next_cluster)) {
      break;
    }
    cluster = next_cluster;
  }
  return offsets;
}

DirEntry Directory::decode(u32 offset, std::span<const u8> raw) const {
  const EntryInfo info = codec_.decode(raw);
  DirEntry entry;
  entry.offset = offset;
  entry.name = info.name;
  entry.attr = info.attr;
  entry.time = info.timestamp.time;
  entry.date = info.timestamp.date;
  entry.cluster = info.cluster;
  entry.size = info.size;
  return entry;
}

std::vector<DirEntry> Directory::entries(u16 dir_cluster) const {
  // 0x00以降は未使用領域なので、それ以降のスロット走査も終える。
  std::vector<DirEntry> result;
  for (u32 offset : slot_offsets(dir_cluster)) {
    const u8 first = disk_.byte(offset);
    if (first == 0) {
      break;
    }
    if (first == 0xE5) {
      continue;
    }
    result.push_back(decode(offset, disk_.bytes(offset, layout::ENTRY_SIZE)));
  }
  return result;
}

std::optional<DirEntry> Directory::find(u16 dir_cluster,
                                        const std::string& name) const {
  const std::string target = codec_.to_cp932(name);
  std::vector<DirEntry> matches;
  for (u32 offset : slot_offsets(dir_cluster)) {
    const u8 first = disk_.byte(offset);
    if (first == 0) {
      break;
    }
    if (first == 0xE5) {
      continue;
    }
    const DirEntry entry = decode(offset, disk_.bytes(offset, layout::ENTRY_SIZE));
    if (!codec_.match(entry.name, target)) {
      continue;
    }
    matches.push_back(entry);
    if (!codec_.msdos()) {
      break;
    }
  }

  if (matches.empty()) {
    return std::nullopt;
  }
  if (matches.size() > 1) {
    throw Error("ambiguous filename: " + name);
  }
  return matches.front();
}

u32 Directory::add(u16 dir_cluster, const NameStruct& structure, u8 attr,
                   u16 cluster, u32 size,
                   std::optional<FatTimestamp> timestamp) {
  for (u32 offset : slot_offsets(dir_cluster)) {
    const u8 first = disk_.byte(offset);
    if (first == 0 || first == 0xE5) {
      const auto entry = codec_.build_entry(structure, attr, cluster, size,
                                            timestamp);
      disk_.write_bytes(offset, std::span<const u8>(entry));
      return offset;
    }
  }

  if (dir_cluster == 0) {
    throw Error("no space in root directory");
  }

  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  // 固定ルートが満杯なら、サブディレクトリ側だけ末尾クラスタを延長する。
  const u16 new_cluster = fat_.alloc(1).front();
  const u32 base = volume_cluster_offset(new_cluster);
  disk_.fill(base, cluster_size, 0);
  const u16 previous = fat_.last(dir_cluster);
  fat_.write(previous, new_cluster);
  const auto entry = codec_.build_entry(structure, attr, cluster, size,
                                        timestamp);
  disk_.write_bytes(base, std::span<const u8>(entry));
  return base;
}

void Directory::update(u32 offset, u8 attr, u16 cluster, u32 size,
                       FatTimestamp timestamp) {
  disk_.set_byte(offset + 11, attr);
  disk_.set_u16(offset + 22, timestamp.time);
  disk_.set_u16(offset + 24, timestamp.date);
  disk_.set_u16(offset + 26, cluster);
  disk_.set_u32(offset + 28, size);
}

void Directory::update(u32 offset, u16 cluster, u32 size) {
  update(offset, disk_.byte(offset + 11), cluster, size, fat_time_encode_now());
}

void Directory::mark_deleted(u32 offset) {
  disk_.set_byte(offset, 0xE5);
}

bool Directory::empty(u16 dir_cluster) const {
  for (u32 offset : slot_offsets(dir_cluster)) {
    const u8 first = disk_.byte(offset);
    if (first == 0) {
      break;
    }
    if (first == 0xE5) {
      continue;
    }
    const DirEntry entry = decode(offset, disk_.bytes(offset, layout::ENTRY_SIZE));
    if (entry.name == "." || entry.name == "..") {
      continue;
    }
    return false;
  }
  return true;
}

}  // namespace hudisk
