//
// HuDiskImage - pc98_image.cpp
//
// T98-Next NHDヘッダー、PC-98パーティション表、FAT16 BPBを解析する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "pc98_image.hpp"

#include "disk_image.hpp"
#include "error.hpp"

// NHDヘッダー、PC-98パーティションテーブル、FAT16 BPBからボリューム配置を求める。
namespace hudisk {

namespace {

constexpr u32 SECTOR_SIZE = 512;
constexpr u32 PARTITION_COUNT = 16;
constexpr u32 PARTITION_ENTRY_SIZE = 32;

// NHDヘッダーに格納されたディスクのCHSジオメトリとセクタ長。
struct Geometry { u32 cylinders; u32 heads; u32 sectors_per_track; u32 sector_size; };

struct NhdLayout {
  u32 data_offset;
  Geometry geometry;
  u32 disk_sectors;
};

// NHDヘッダーの識別子、ジオメトリ、データ領域サイズを共通して検査する。
NhdLayout read_nhd_layout(const DiskImage& disk) {
  constexpr char signature[] = "T98HDDIMAGE.R0";
  for (u32 i = 0; i < sizeof(signature); ++i)
    if (disk.byte(i) != static_cast<u8>(signature[i]))
      throw Error("invalid NHD image signature");

  const u32 data_offset = disk.u32_at(0x110);
  const Geometry geometry{disk.u32_at(0x114), disk.u16_at(0x118),
                          disk.u16_at(0x11A), disk.u16_at(0x11C)};
  if (data_offset < 512 || data_offset > disk.size() || geometry.cylinders == 0 ||
      geometry.heads == 0 || geometry.sectors_per_track == 0 ||
      geometry.sector_size != SECTOR_SIZE ||
      geometry.cylinders > 0xFFFFFFFFu / geometry.heads ||
      geometry.cylinders * geometry.heads > 0xFFFFFFFFu / geometry.sectors_per_track)
    throw Error("unsupported NHD geometry or sector size");
  const u32 disk_sectors =
      geometry.cylinders * geometry.heads * geometry.sectors_per_track;
  if (disk_sectors > (disk.size() - data_offset) / SECTOR_SIZE ||
      data_offset + disk_sectors * SECTOR_SIZE != disk.size())
    throw Error("NHD data size does not match geometry");

  return {data_offset, geometry, disk_sectors};
}

// セクタ番号を0始まりとして、CHSをディスクデータ領域内のLBAへ変換する。
u32 chs_lba(const DiskImage& disk, u32 offset, const Geometry& geometry) {
  const u32 sector = disk.byte(offset);
  const u32 head = disk.byte(offset + 1);
  const u32 cylinder = disk.u16_at(offset + 2);
  if (sector >= geometry.sectors_per_track || head >= geometry.heads ||
      cylinder >= geometry.cylinders) throw Error("PC-98 partition CHS is outside NHD geometry");
  return (cylinder * geometry.heads + head) * geometry.sectors_per_track + sector;
}

// 32バイトすべてがゼロのエントリを未割り当てとして扱う。
bool empty_entry(const DiskImage& disk, u32 offset) {
  for (u32 i = 0; i < PARTITION_ENTRY_SIZE; ++i) if (disk.byte(offset + i) != 0) return false;
  return true;
}

}  // namespace

u32 pc98_data_offset(const DiskImage& disk) {
  return read_nhd_layout(disk).data_offset;
}

VolumeLayout pc98_hdd_volume(DiskImage& disk, u32 partition_number) {
  if (partition_number == 0 || partition_number > PARTITION_COUNT)
    throw Error("partition number must be in the range 1..16");
  const NhdLayout layout = read_nhd_layout(disk);
  const u32 data_offset = layout.data_offset;
  const Geometry& geometry = layout.geometry;
  const u32 disk_sectors = layout.disk_sectors;

  // パーティション表はディスクデータ領域のLBA 1に置かれる。
  const u32 table = data_offset + SECTOR_SIZE;
  const u32 selected_offset = table + (partition_number - 1) * PARTITION_ENTRY_SIZE;
  if (empty_entry(disk, selected_offset)) throw Error("partition is not allocated");
  const u32 start = chs_lba(disk, selected_offset + 8, geometry);
  const u32 end = chs_lba(disk, selected_offset + 12, geometry);
  if (start > end || end >= disk_sectors) throw Error("invalid PC-98 partition extent");

  for (u32 index = 1; index <= PARTITION_COUNT; ++index) {
    const u32 entry = table + (index - 1) * PARTITION_ENTRY_SIZE;
    if (index == partition_number || empty_entry(disk, entry)) continue;
    const u32 other_start = chs_lba(disk, entry + 8, geometry);
    const u32 other_end = chs_lba(disk, entry + 12, geometry);
    if (other_start > other_end || (start <= other_end && other_start <= end))
      throw Error("overlapping or invalid PC-98 partition table entries");
  }

  const u32 partition_offset = data_offset + start * SECTOR_SIZE;
  const u32 partition_sectors = end - start + 1;
  // BPBの相対セクタ位置からFAT、固定ルート、データ領域の境界を組み立てる。
  const u32 bps = disk.u16_at(partition_offset + 0x0B);
  const u32 spc = disk.byte(partition_offset + 0x0D);
  const u32 reserved = disk.u16_at(partition_offset + 0x0E);
  const u32 fats = disk.byte(partition_offset + 0x10);
  const u32 roots = disk.u16_at(partition_offset + 0x11);
  u32 total = disk.u16_at(partition_offset + 0x13);
  const u32 fat_size = disk.u16_at(partition_offset + 0x16);
  if (total == 0) total = disk.u32_at(partition_offset + 0x20);
  if (bps != SECTOR_SIZE || spc == 0 || (spc & (spc - 1)) != 0 || reserved == 0 ||
      fats != 2 || roots == 0 || fat_size == 0 || total == 0)
    throw Error("unsupported PC-98 HDD BPB");
  const u32 root_sector = reserved + fats * fat_size;
  const u32 root_sectors = (roots * 32 + bps - 1) / bps;
  const u32 data_sector = root_sector + root_sectors;
  if (total > partition_sectors || total <= data_sector)
    throw Error("PC-98 filesystem extends beyond partition");
  const u32 clusters = (total - data_sector) / spc;
  if (clusters <= 4085 || clusters + 1 > layout::FAT16_CHAIN_MAX ||
      (clusters + 2) * 2 > fat_size * bps)
    throw Error("PC-98 partition is not supported FAT16");

  VolumeLayout volume;
  volume.partition_offset = partition_offset;
  volume.sector_size = bps;
  volume.sector_count = total;
  volume.sectors_per_cluster = spc;
  volume.fat1_sector = reserved;
  volume.fat2_sector = reserved + fat_size;
  volume.fat_sectors = fat_size;
  volume.root_sector = root_sector;
  volume.root_sectors = root_sectors;
  volume.root_entries = roots;
  volume.data_sector = data_sector;
  volume.max_cluster = clusters + 1;
  volume.fat16 = true;
  return volume;
}

}  // namespace hudisk
