#include "fat12.hpp"

#include <vector>

#include "disk_image.hpp"
#include "error.hpp"
#include "layout.hpp"

namespace hudisk {

Fat12::Fat12(DiskImage& disk) : disk_(disk) {}

u32 Fat12::fat_offset(u32 sector, u16 cluster) const {
  return sector * layout::SECTOR_SIZE + cluster + cluster / 2;
}

u16 Fat12::read(u16 cluster) const {
  const u32 offset = fat_offset(layout::FAT1_START, cluster);
  const u16 low = disk_.byte(offset);
  const u16 high = disk_.byte(offset + 1);
  if (cluster % 2 == 0) {
    return static_cast<u16>((low | (high << 8)) & 0x0FFF);
  }
  return static_cast<u16>(((low >> 4) | (high << 4)) & 0x0FFF);
}

void Fat12::write(u16 cluster, u16 value) {
  const u32 sectors[2] = {layout::FAT1_START, layout::FAT2_START};
  for (u32 sector : sectors) {
    const u32 offset = fat_offset(sector, cluster);
    u16 low = disk_.byte(offset);
    u16 high = disk_.byte(offset + 1);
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
  return cluster >= layout::FIRST_CLUSTER && cluster <= layout::MAX_CLUSTER;
}

bool Fat12::chain_end(u16 value) const {
  return value >= layout::FAT_END_MIN;
}

bool Fat12::continues(u16 value) const {
  return value >= layout::FIRST_CLUSTER && value <= layout::FAT_CHAIN_MAX;
}

std::vector<u16> Fat12::alloc(u32 count) {
  if (count == 0) {
    return {};
  }

  std::vector<u16> free_clusters;
  for (u32 cluster = layout::FIRST_CLUSTER; cluster <= layout::MAX_CLUSTER; ++cluster) {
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
  write(free_clusters.back(), layout::FAT_END);
  return free_clusters;
}

void Fat12::free_chain(u16 start_cluster) {
  std::vector<bool> seen(static_cast<usize>(layout::MAX_CLUSTER) + 1, false);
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
  std::vector<u16> result;
  std::vector<bool> seen(static_cast<usize>(layout::MAX_CLUSTER) + 1, false);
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
      break;
    }
    cluster = next_cluster;
  }

  if (limit && result.size() < *limit) {
    throw Error("invalid FAT chain");
  }
  return result;
}

u16 Fat12::last(u16 start_cluster) const {
  std::vector<bool> seen(static_cast<usize>(layout::MAX_CLUSTER) + 1, false);
  u16 cluster = start_cluster;
  for (;;) {
    if (seen[cluster]) {
      throw Error("invalid FAT chain");
    }
    seen[cluster] = true;
    const u16 next_cluster = read(cluster);
    if (!continues(next_cluster)) {
      return cluster;
    }
    cluster = next_cluster;
  }
}

void Fat12::sync() {
  const u32 size = layout::FAT_SECTORS * layout::SECTOR_SIZE;
  disk_.copy(layout::FAT1_START * layout::SECTOR_SIZE,
             layout::FAT2_START * layout::SECTOR_SIZE, size);
}

}  // namespace hudisk
