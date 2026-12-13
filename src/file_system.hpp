#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dir_entry.hpp"
#include "disk_image.hpp"
#include "layout.hpp"
#include "types.hpp"

namespace hudisk {

class Fat12;
class Directory;
class NameCodec;

class FileSystem {
 public:
  FileSystem(DiskImage& disk, Fat12& fat, Directory& directory,
             const NameCodec& codec,
             VolumeLayout volume = layout::floppy_volume());

  template <typename F>
  void transaction(F&& body) {
    disk_.transaction(std::forward<F>(body));
  }

  void flush();

  std::vector<std::string> parse_path(std::string_view path) const;
  std::string display_path(std::string_view path) const;

  std::vector<DirEntry> list(std::string_view path) const;
  u16 resolve_dir(std::string_view path) const;
  u16 resolve_dir_from_components(const std::vector<std::string>& components) const;
  std::pair<u16, DirEntry> resolve_entry(std::string_view path) const;
  std::optional<DirEntry> lookup_entry(std::string_view path) const;

  std::string read(const DirEntry& entry) const;

  void create_or_overwrite(u16 parent_cluster, const std::string& name,
                           std::string_view data);
  void create(u16 parent_cluster, const std::string& name, std::string_view data);
  void overwrite(const DirEntry& entry, std::string_view data);

  void mkdir(std::string_view path);
  void rmdir(std::string_view path);
  void rm(std::string_view path);

 private:
  std::pair<u16, u32> write_data(std::string_view data);
  u32 cluster_offset(u16 cluster) const;

  DiskImage& disk_;
  Fat12& fat_;
  Directory& directory_;
  const NameCodec& codec_;
  VolumeLayout volume_;
};

}  // namespace hudisk
