//
// HuDiskImage - file_system.hpp
//
// pathname解決、ディレクトリ操作、ファイル内容の読書きと削除を実装する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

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

// pathname解決からファイル内容の読書きまでをまとめる高水準操作層。
class FileSystem {
 public:
  FileSystem(DiskImage& disk, Fat12& fat, Directory& directory,
             const NameCodec& codec,
             VolumeLayout volume = layout::floppy_volume());

  // 複数のディスク変更を一まとまりとして実行し、例外時に全体を戻す。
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
  void import_xdf(const FileSystem& source);
  void create(u16 parent_cluster, const std::string& name, std::string_view data);
  void overwrite(const DirEntry& entry, std::string_view data);

  void mkdir(std::string_view path);
  void rmdir(std::string_view path);
  void rm(std::string_view path);

 private:
  std::pair<u16, u32> write_data(std::string_view data);
  u32 cluster_offset(u16 cluster) const;
  void import_directory(const FileSystem& source, u16 source_cluster,
                        u16 destination_cluster,
                        std::vector<u16>& visited_source_directories);

  DiskImage& disk_;
  Fat12& fat_;
  Directory& directory_;
  const NameCodec& codec_;
  VolumeLayout volume_;
};

}  // namespace hudisk
