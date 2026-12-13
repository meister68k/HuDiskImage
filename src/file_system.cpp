//
// HuDiskImage - file_system.cpp
//
// pathname解決、ディレクトリ操作、ファイル内容の読書きと削除を実装する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "file_system.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "disk_image.hpp"
#include "directory.hpp"
#include "error.hpp"
#include "fat12.hpp"
#include "layout.hpp"
#include "name_codec.hpp"

namespace hudisk {

namespace {

// CP932名をバイト列として比較し、一覧表示順をホスト環境に依存させない。
bool byte_less(const std::string& first, const std::string& second) {
  const std::size_t length = std::min(first.size(), second.size());
  const int comparison = std::memcmp(first.data(), second.data(), length);
  if (comparison != 0) {
    return comparison < 0;
  }
  return first.size() < second.size();
}

}  // namespace

FileSystem::FileSystem(DiskImage& disk, Fat12& fat, Directory& directory,
                       const NameCodec& codec, VolumeLayout volume)
    : disk_(disk), fat_(fat), directory_(directory), codec_(codec), volume_(volume) {}

u32 FileSystem::cluster_offset(u16 cluster) const {
  // ボリューム先頭とデータ領域先頭を加え、クラスタ番号2からの相対位置を求める。
  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  return volume_.partition_offset + volume_.data_sector * volume_.sector_size +
         (static_cast<u32>(cluster) - 2) * cluster_size;
}

void FileSystem::flush() {
  fat_.sync();
  disk_.save();
}

std::vector<std::string> FileSystem::parse_path(std::string_view path) const {
  // 区切り文字を統一し、`.`と`..`をルートより上へ出ないよう正規化する。
  if (path.empty()) {
    throw Error("invalid pathname");
  }
  if (path.find(':') != std::string_view::npos) {
    throw Error("drive letter not supported");
  }

  std::vector<std::string> parts;
  std::string current;
  for (char character : path) {
    if (character == '/' || character == '\\') {
      if (!current.empty()) {
        parts.push_back(current);
        current.clear();
      }
    } else {
      current.push_back(character);
    }
  }
  if (!current.empty()) {
    parts.push_back(current);
  }

  std::vector<std::string> normalized;
  for (const std::string& part : parts) {
    if (part == ".") {
      continue;
    }
    if (part == "..") {
      if (!normalized.empty()) {
        normalized.pop_back();
      }
    } else {
      normalized.push_back(part);
    }
  }
  return normalized;
}

std::string FileSystem::display_path(std::string_view path) const {
  const std::vector<std::string> components = parse_path(path);
  std::string result = "/";
  for (std::size_t index = 0; index < components.size(); ++index) {
    if (index != 0) {
      result.push_back('/');
    }
    result += components[index];
  }
  return result;
}

std::vector<DirEntry> FileSystem::list(std::string_view path) const {
  const u16 cluster = resolve_dir(path);
  std::vector<DirEntry> entries = directory_.entries(cluster);
  std::sort(entries.begin(), entries.end(),
            [](const DirEntry& first, const DirEntry& second) {
              return byte_less(first.name, second.name);
            });
  return entries;
}

u16 FileSystem::resolve_dir(std::string_view path) const {
  return resolve_dir_from_components(parse_path(path));
}

u16 FileSystem::resolve_dir_from_components(
    const std::vector<std::string>& components) const {
  u16 cluster = 0;
  for (const std::string& component : components) {
    const auto entry = directory_.find(cluster, component);
    if (!entry) {
      throw Error("not found: " + component);
    }
    if (!entry->directory()) {
      throw Error("not a directory: " + component);
    }
    cluster = entry->cluster;
  }
  return cluster;
}

std::pair<u16, DirEntry> FileSystem::resolve_entry(std::string_view path) const {
  const std::vector<std::string> components = parse_path(path);
  if (components.empty()) {
    throw Error("invalid pathname");
  }

  const std::vector<std::string> parent_components(components.begin(),
                                                   components.end() - 1);
  const u16 parent = resolve_dir_from_components(parent_components);
  const std::string& name = components.back();
  const auto entry = directory_.find(parent, name);
  if (!entry) {
    throw Error("not found: " + name);
  }
  return {parent, *entry};
}

std::optional<DirEntry> FileSystem::lookup_entry(std::string_view path) const {
  const std::vector<std::string> components = parse_path(path);
  if (components.empty()) {
    return std::nullopt;
  }

  const std::vector<std::string> parent_components(components.begin(),
                                                   components.end() - 1);
  const u16 parent = resolve_dir_from_components(parent_components);
  return directory_.find(parent, components.back());
}

std::string FileSystem::read(const DirEntry& entry) const {
  if (entry.size == 0) {
    return {};
  }

  // ファイルサイズに必要なクラスタ数だけ読み、末尾クラスタの余分なバイトを落とす。
  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  const u32 count = (entry.size + cluster_size - 1) / cluster_size;
  const std::vector<u16> clusters = fat_.chain(entry.cluster, count);
  std::string result;
  result.reserve(entry.size);
  for (u16 cluster : clusters) {
    const std::span<const u8> chunk = disk_.bytes(cluster_offset(cluster), cluster_size);
    result.append(reinterpret_cast<const char*>(chunk.data()), chunk.size());
  }
  result.resize(entry.size);
  return result;
}

void FileSystem::create_or_overwrite(u16 parent_cluster, const std::string& name,
                                     std::string_view data) {
  const auto entry = directory_.find(parent_cluster, name);
  if (entry) {
    if (entry->directory()) {
      throw Error("cannot overwrite directory");
    }
    if (entry->volume()) {
      throw Error("cannot overwrite volume label");
    }
    overwrite(*entry, data);
    return;
  }
  create(parent_cluster, name, data);
}

void FileSystem::create(u16 parent_cluster, const std::string& name,
                        std::string_view data) {
  const NameStruct structure = codec_.encode(name);
  const auto [cluster, size] = write_data(data);
  directory_.add(parent_cluster, structure, 0x20, cluster, size);
}

void FileSystem::overwrite(const DirEntry& entry, std::string_view data) {
  // 新しいデータを確保してからエントリを差し替え、最後に旧チェーンを解放する。
  const u16 old_cluster = entry.cluster;
  const auto [cluster, size] = write_data(data);
  directory_.update(entry.offset, cluster, size);
  fat_.free_chain(old_cluster);
}

void FileSystem::mkdir(std::string_view path) {
  std::vector<std::string> components = parse_path(path);
  if (components.empty()) {
    throw Error("invalid pathname");
  }

  const std::string name = components.back();
  components.pop_back();
  const u16 parent = resolve_dir_from_components(components);
  if (directory_.find(parent, name)) {
    throw Error("file exists");
  }

  const NameStruct structure = codec_.encode(name);
  const u16 cluster = fat_.alloc(1).front();
  const u32 base = cluster_offset(cluster);
  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  disk_.fill(base, cluster_size, 0);

  // DOS互換の`.`と`..`エントリを作り、親クラスタを上位ディレクトリとして記録する。
  const auto dot = codec_.build_entry(codec_.dot_struct("."), 0x10, cluster, 0);
  disk_.write_bytes(base, std::span<const u8>(dot));
  const auto dotdot = codec_.build_entry(codec_.dot_struct(".."), 0x10, parent, 0);
  disk_.write_bytes(base + layout::ENTRY_SIZE, std::span<const u8>(dotdot));
  directory_.add(parent, structure, 0x10, cluster, 0);
}

void FileSystem::rmdir(std::string_view path) {
  std::vector<std::string> components = parse_path(path);
  if (components.empty()) {
    throw Error("cannot remove root directory");
  }

  const std::string name = components.back();
  components.pop_back();
  const u16 parent = resolve_dir_from_components(components);
  const auto entry = directory_.find(parent, name);
  if (!entry) {
    throw Error("not found: " + name);
  }
  if (!entry->directory()) {
    throw Error("not a directory");
  }
  if (!directory_.empty(entry->cluster)) {
    throw Error("directory not empty");
  }

  fat_.free_chain(entry->cluster);
  directory_.mark_deleted(entry->offset);
}

void FileSystem::rm(std::string_view path) {
  const auto resolved = resolve_entry(path);
  const DirEntry& entry = resolved.second;
  if (entry.directory()) {
    throw Error("is a directory");
  }
  if (entry.volume()) {
    throw Error("cannot remove volume label");
  }

  fat_.free_chain(entry.cluster);
  directory_.mark_deleted(entry.offset);
}

std::pair<u16, u32> FileSystem::write_data(std::string_view data) {
  if (data.size() > std::numeric_limits<u32>::max()) {
    throw Error("no space on image");
  }

  const u32 size = static_cast<u32>(data.size());
  const u32 cluster_size = volume_.sector_size * volume_.sectors_per_cluster;
  // データをクラスタ単位で確保し、最終クラスタの未使用部分はゼロで埋める。
  const u32 count = (size + cluster_size - 1) / cluster_size;
  const std::vector<u16> clusters = fat_.alloc(count);

  for (std::size_t index = 0; index < clusters.size(); ++index) {
    const u32 offset = cluster_offset(clusters[index]);
    Bytes buffer(cluster_size, 0);
    const u32 start = static_cast<u32>(index) * cluster_size;
    const u32 chunk = std::min(cluster_size, size - start);
    std::memcpy(buffer.data(), data.data() + start, chunk);
    disk_.write_bytes(offset, std::span<const u8>(buffer));
  }

  const u16 first_cluster = clusters.empty() ? 0 : clusters.front();
  return {first_cluster, size};
}

}  // namespace hudisk
