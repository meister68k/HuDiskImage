//
// HuDiskImage - hdd_image.cpp
//
// SASI rawイメージのHuman68kパーティション表とFAT16 BPBを解析する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "hdd_image.hpp"

#include <algorithm>
#include <array>

#include "disk_image.hpp"
#include "error.hpp"

namespace hudisk {

namespace {

// Human68kのパーティション表とBPBはビッグエンディアンの値を含む。
u32 be24(const DiskImage& disk, u32 offset) {
  return (static_cast<u32>(disk.byte(offset)) << 16) |
         (static_cast<u32>(disk.byte(offset + 1)) << 8) |
         static_cast<u32>(disk.byte(offset + 2));
}

u32 be32(const DiskImage& disk, u32 offset) {
  return (static_cast<u32>(disk.byte(offset)) << 24) |
         (static_cast<u32>(disk.byte(offset + 1)) << 16) |
         (static_cast<u32>(disk.byte(offset + 2)) << 8) |
         static_cast<u32>(disk.byte(offset + 3));
}

u16 be16(const DiskImage& disk, u32 offset) {
  return static_cast<u16>((static_cast<u16>(disk.byte(offset)) << 8) |
                          static_cast<u16>(disk.byte(offset + 1)));
}

struct Partition {
  u32 start_record;
  u32 record_count;
  u8 flags;
};

Partition read_partition(const DiskImage& disk, u32 number) {
  // 先頭レコードにある管理領域を越えた後、16バイト単位で番号を引く。
  const u32 offset = layout::HDD_PARTITION_TABLE_OFFSET + 16 + (number - 1) * 16;
  Partition partition{be24(disk, offset + 9), be32(disk, offset + 12),
                      disk.byte(offset + 8)};
  if (partition.start_record == 0 || partition.record_count == 0) {
    throw Error("partition is not allocated");
  }
  if ((partition.flags & 1) != 0) {
    throw Error("partition is disabled");
  }
  if (partition.flags != 0 && partition.flags != 2) {
    throw Error("invalid partition flags");
  }
  return partition;
}

Partition validated_partition_region(const DiskImage& disk, u32 partition_number) {
  // BPB検査より先に、テーブルと選択範囲だけを確認できるよう共通化する。
  if (partition_number == 0 || partition_number > layout::HDD_PARTITION_COUNT) {
    throw Error("partition number must be in the range 1..15");
  }
  if (disk.size() < layout::HDD_PARTITION_TABLE_OFFSET +
                        layout::HDD_PARTITION_TABLE_SIZE ||
      disk.size() % layout::HDD_RECORD_SIZE != 0) {
    throw Error("invalid HDD image size");
  }
  const u32 image_records = static_cast<u32>(disk.size() / layout::HDD_RECORD_SIZE);
  if (image_records > layout::HDD_MAX_RECORDS) {
    throw Error("HDD image exceeds 40MB limit");
  }

  if (disk.byte(layout::HDD_PARTITION_TABLE_OFFSET) != 'X' ||
      disk.byte(layout::HDD_PARTITION_TABLE_OFFSET + 1) != '6' ||
      disk.byte(layout::HDD_PARTITION_TABLE_OFFSET + 2) != '8' ||
      disk.byte(layout::HDD_PARTITION_TABLE_OFFSET + 3) != 'K') {
    throw Error("invalid Human68k partition table");
  }
  const u32 declared_records = be32(disk, layout::HDD_PARTITION_TABLE_OFFSET + 4);
  if (declared_records == 0 || declared_records > image_records ||
      declared_records > layout::HDD_MAX_RECORDS) {
    throw Error("invalid HDD record count");
  }

  const Partition selected = read_partition(disk, partition_number);
  const u32 selected_end = selected.start_record + selected.record_count;
  if (selected.start_record < 5 || selected_end < selected.start_record ||
      selected_end > declared_records) {
    throw Error("partition extends beyond HDD image");
  }
  for (u32 index = 1; index <= layout::HDD_PARTITION_COUNT; ++index) {
    if (index == partition_number) {
      continue;
    }
    const u32 offset = layout::HDD_PARTITION_TABLE_OFFSET + 16 + (index - 1) * 16;
    const u32 other_start = be24(disk, offset + 9);
    const u32 other_size = be32(disk, offset + 12);
    if (other_start == 0 || other_size == 0) {
      continue;
    }
    const u32 other_end = other_start + other_size;
    if (other_end < other_start ||
        (selected.start_record < other_end && other_start < selected_end)) {
      throw Error("overlapping or invalid partition table entries");
    }
  }

  const u32 partition_offset = selected.start_record * layout::HDD_RECORD_SIZE;
  const u32 partition_bytes = selected.record_count * layout::HDD_RECORD_SIZE;
  if (partition_offset > disk.size() || partition_bytes > disk.size() - partition_offset) {
    throw Error("partition extends beyond HDD image");
  }
  return selected;
}

}  // namespace

VolumeLayout hdd_volume(DiskImage& disk, u32 partition_number) {
  // SASI全体の上限、パーティション範囲、FAT16の領域配置を順に検証する。
  const Partition selected = validated_partition_region(disk, partition_number);

  const u32 partition_offset = selected.start_record * layout::HDD_RECORD_SIZE;
  const u32 partition_bytes = selected.record_count * layout::HDD_RECORD_SIZE;
  if (partition_offset > disk.size() || partition_bytes > disk.size() - partition_offset) {
    throw Error("partition extends beyond HDD image");
  }

  const u32 bps = be16(disk, partition_offset + 0x12);
  const u32 sectors_per_cluster = disk.byte(partition_offset + 0x14);
  const u32 fat_count = disk.byte(partition_offset + 0x15);
  const u32 reserved_sectors = be16(disk, partition_offset + 0x16);
  const u32 root_entries = be16(disk, partition_offset + 0x18);
  const u32 total_sectors = be16(disk, partition_offset + 0x1A);
  const u32 fat_sectors = disk.byte(partition_offset + 0x1D);

  if (bps != layout::SECTOR_SIZE || sectors_per_cluster == 0 ||
      (sectors_per_cluster & (sectors_per_cluster - 1)) != 0 || fat_count != 2 ||
      reserved_sectors == 0 || root_entries == 0 ||
      root_entries > layout::HDD_ROOT_ENTRIES_MAX || total_sectors == 0 ||
      fat_sectors == 0) {
    throw Error("unsupported Human68k HDD BPB");
  }

  const u32 root_sector = reserved_sectors + fat_count * fat_sectors;
  const u32 root_bytes = root_entries * layout::ENTRY_SIZE;
  const u32 root_sectors = (root_bytes + bps - 1) / bps;
  const u32 data_sector = root_sector + root_sectors;
  if (total_sectors <= data_sector ||
      total_sectors > partition_bytes / bps) {
    throw Error("Human68k filesystem extends beyond partition");
  }
  const u32 cluster_count = (total_sectors - data_sector) / sectors_per_cluster;
  if (cluster_count <= 4085 || cluster_count + 1 > layout::FAT16_CHAIN_MAX) {
    throw Error("HDD partition is not supported FAT16");
  }
  const u32 fat_bytes = fat_sectors * bps;
  if ((cluster_count + 2) * 2 > fat_bytes) {
    throw Error("HDD FAT is too small");
  }

  VolumeLayout volume;
  volume.partition_offset = partition_offset;
  volume.sector_size = bps;
  volume.sector_count = total_sectors;
  volume.sectors_per_cluster = sectors_per_cluster;
  volume.fat1_sector = reserved_sectors;
  volume.fat2_sector = reserved_sectors + fat_sectors;
  volume.fat_sectors = fat_sectors;
  volume.root_sector = root_sector;
  volume.root_sectors = root_sectors;
  volume.root_entries = root_entries;
  volume.data_sector = data_sector;
  volume.max_cluster = cluster_count + 1;
  volume.fat16 = true;
  volume.fat16_big_endian = true;
  return volume;
}

void format_human68k_partition(DiskImage& disk, u32 partition_number) {
  // 既存パーティションの範囲だけを消去し、Human68kの1024バイトFAT16を作る。
  const Partition selected = validated_partition_region(disk, partition_number);
  const u32 partition_offset = selected.start_record * layout::HDD_RECORD_SIZE;
  const u32 partition_bytes = selected.record_count * layout::HDD_RECORD_SIZE;
  const u32 total_sectors = partition_bytes / layout::SECTOR_SIZE;
  constexpr u32 bytes_per_sector = layout::SECTOR_SIZE;
  constexpr u32 sectors_per_cluster = 1;
  constexpr u32 reserved_sectors = 1;
  constexpr u32 fat_count = 2;
  constexpr u32 root_entries = 512;
  constexpr u32 root_sectors =
      (root_entries * layout::ENTRY_SIZE + bytes_per_sector - 1) / bytes_per_sector;

  if (total_sectors > 0xFFFF) {
    throw Error("partition is too large for Human68k FAT16 format");
  }

  u32 fat_sectors = 1;
  u32 cluster_count = 0;
  for (;;) {
    const u32 overhead = reserved_sectors + fat_count * fat_sectors + root_sectors;
    if (total_sectors <= overhead) {
      throw Error("partition is too small for Human68k FAT16 format");
    }
    cluster_count = total_sectors - overhead;
    const u32 needed_fat_sectors =
        ((cluster_count + 2) * 2 + bytes_per_sector - 1) / bytes_per_sector;
    if (needed_fat_sectors == fat_sectors) {
      break;
    }
    if (needed_fat_sectors > 0xFF) {
      throw Error("FAT is too large for Human68k BPB");
    }
    fat_sectors = needed_fat_sectors;
  }
  if (cluster_count <= 4085 || cluster_count + 1 > layout::FAT16_CHAIN_MAX) {
    throw Error("partition size is outside supported Human68k FAT16 range");
  }

  const u32 fat_bytes = fat_sectors * bytes_per_sector;
  if ((cluster_count + 2) * 2 > fat_bytes) {
    throw Error("FAT is too small for Human68k FAT16 format");
  }

  disk.fill(partition_offset, partition_bytes, 0);
  std::array<u8, bytes_per_sector> boot{};
  boot[0] = 0x60;
  boot[1] = 0xFE;
  constexpr std::array<u8, 15> oem = {
      'H', 'u', 'H', 'D', 'D', 'i', 'm', 'a', 'g', 'e', ' ', '1', '.', '0', '0'};
  std::copy(oem.begin(), oem.end(), boot.begin() + 2);
  boot[17] = ' ';
  const auto put_be16_array = [&boot](u32 offset, u16 value) {
    boot[offset] = static_cast<u8>(value >> 8);
    boot[offset + 1] = static_cast<u8>(value);
  };
  put_be16_array(0x12, static_cast<u16>(bytes_per_sector));
  boot[0x14] = static_cast<u8>(sectors_per_cluster);
  boot[0x15] = static_cast<u8>(fat_count);
  put_be16_array(0x16, static_cast<u16>(reserved_sectors));
  put_be16_array(0x18, static_cast<u16>(root_entries));
  put_be16_array(0x1A, static_cast<u16>(total_sectors));
  boot[0x1C] = 0xF8;
  boot[0x1D] = static_cast<u8>(fat_sectors);
  disk.write_bytes(partition_offset, boot);

  Bytes fat(fat_bytes, 0);
  fat[0] = 0xF8;
  fat[1] = 0xFF;
  fat[2] = 0xFF;
  fat[3] = 0xFF;
  for (u32 index = 0; index < fat_count; ++index) {
    const u32 offset = partition_offset +
        (reserved_sectors + index * fat_sectors) * bytes_per_sector;
    disk.write_bytes(offset, fat);
  }
}

void write_partition_ipl(DiskImage& disk, u32 partition_number,
                         std::span<const u8> ipl, bool write_bpb) {
  // パーティション先頭のIPL領域だけを書き換え、必要ならBPB項目も更新する。
  const Partition selected = validated_partition_region(disk, partition_number);
  if (ipl.size() != layout::IPL_SIZE) {
    throw Error("IPL file must be exactly 1024 bytes");
  }
  const u32 partition_offset = selected.start_record * layout::HDD_RECORD_SIZE;
  const u32 partition_bytes = selected.record_count * layout::HDD_RECORD_SIZE;
  if (partition_bytes < layout::IPL_SIZE) {
    throw Error("partition is too small for IPL");
  }

  Bytes data(ipl.begin(), ipl.end());
  if (write_bpb) {
    const u32 total_sectors = partition_bytes / layout::SECTOR_SIZE;
    if (total_sectors > 0xFFFF) {
      throw Error("partition is too large for BPB");
    }
    data[0x1A] = static_cast<u8>(total_sectors >> 8);
    data[0x1B] = static_cast<u8>(total_sectors & 0xFF);
    data[0x1E] = static_cast<u8>(selected.start_record >> 24);
    data[0x1F] = static_cast<u8>((selected.start_record >> 16) & 0xFF);
    data[0x20] = static_cast<u8>((selected.start_record >> 8) & 0xFF);
    data[0x21] = static_cast<u8>(selected.start_record & 0xFF);
  }
  disk.write_bytes(partition_offset, std::span<const u8>(data));
}

}  // namespace hudisk
