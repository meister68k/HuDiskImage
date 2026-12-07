#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "directory.hpp"
#include "disk_image.hpp"
#include "encoding.hpp"
#include "error.hpp"
#include "fat12.hpp"
#include "file_system.hpp"
#include "layout.hpp"
#include "name_codec.hpp"

namespace fs = std::filesystem;
using namespace hudisk;

namespace {

int checks = 0;
int failures = 0;

void check(const std::string& description, bool condition) {
  ++checks;
  if (condition) {
    std::cout << ".";
  } else {
    ++failures;
    std::cout << "\nFAIL: " << description;
  }
}

template <typename F>
void check_throws(const std::string& description, F&& body) {
  bool thrown = false;
  try {
    body();
  } catch (const Error&) {
    thrown = true;
  }
  check(description, thrown);
}

template <std::size_t N>
std::array<u8, N> bytes_array(std::string_view bytes, u8 fill = 0) {
  std::array<u8, N> result{};
  result.fill(fill);
  const std::size_t count = std::min(result.size(), bytes.size());
  for (std::size_t index = 0; index < count; ++index) {
    result[index] = static_cast<u8>(bytes[index]);
  }
  return result;
}

template <std::size_t N>
std::string array_string(const std::array<u8, N>& value) {
  return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

void write_raw(const std::string& path, std::string_view data) {
  std::ofstream output(encoding::path_from_utf8(path),
                       std::ios::binary | std::ios::trunc);
  output.write(data.data(), static_cast<std::streamsize>(data.size()));
}

class XdfBuilder {
 public:
  XdfBuilder() : data_(layout::IMAGE_SIZE, 0) {
    write_fat(0, layout::FAT_END);
    write_fat(1, layout::FAT_END);
  }

  u8 byte(u32 offset) const { return data_[offset]; }

  u16 fat(u16 cluster) const {
    const u32 offset = layout::FAT1_START * layout::SECTOR_SIZE + cluster + cluster / 2;
    const u16 low = data_[offset];
    const u16 high = data_[offset + 1];
    if (cluster % 2 == 0) {
      return static_cast<u16>((low | (high << 8)) & 0x0FFF);
    }
    return static_cast<u16>(((low >> 4) | (high << 4)) & 0x0FFF);
  }

  void write_fat(u16 cluster, u16 value) {
    const u32 sectors[2] = {layout::FAT1_START, layout::FAT2_START};
    for (u32 sector : sectors) {
      const u32 offset = sector * layout::SECTOR_SIZE + cluster + cluster / 2;
      u16 low = data_[offset];
      u16 high = data_[offset + 1];
      u16 word = static_cast<u16>(low | (high << 8));
      if (cluster % 2 == 0) {
        word = static_cast<u16>((word & 0xF000) | (value & 0x0FFF));
      } else {
        word = static_cast<u16>((word & 0x000F) | ((value & 0x0FFF) << 4));
      }
      data_[offset] = static_cast<u8>(word & 0xFF);
      data_[offset + 1] = static_cast<u8>((word >> 8) & 0xFF);
    }
  }

  std::vector<u16> alloc(u32 count) {
    if (count == 0) {
      return {};
    }
    std::vector<u16> free_clusters;
    for (u32 cluster = layout::FIRST_CLUSTER; cluster <= layout::MAX_CLUSTER; ++cluster) {
      if (fat(static_cast<u16>(cluster)) == 0) {
        free_clusters.push_back(static_cast<u16>(cluster));
        if (free_clusters.size() == count) {
          break;
        }
      }
    }
    if (free_clusters.size() < count) {
      throw Error("no space");
    }
    for (std::size_t index = 0; index + 1 < free_clusters.size(); ++index) {
      write_fat(free_clusters[index], free_clusters[index + 1]);
    }
    if (!free_clusters.empty()) {
      write_fat(free_clusters.back(), layout::FAT_END);
    }
    return free_clusters;
  }

  void free_clusters(std::initializer_list<u16> clusters) {
    for (u16 cluster : clusters) {
      write_fat(cluster, 0);
    }
  }

  u32 cluster_offset(u16 cluster) const {
    return (layout::DATA_START + static_cast<u32>(cluster) - 2) * layout::SECTOR_SIZE;
  }

  void write_chain(const std::vector<u16>& clusters, std::string_view bytes) {
    for (std::size_t index = 0; index < clusters.size(); ++index) {
      const u32 offset = cluster_offset(clusters[index]);
      std::fill(data_.begin() + offset, data_.begin() + offset + layout::SECTOR_SIZE, 0);
      const u32 start = static_cast<u32>(index) * layout::SECTOR_SIZE;
      const u32 chunk = std::min<u32>(layout::SECTOR_SIZE,
                                      static_cast<u32>(bytes.size()) - start);
      std::memcpy(data_.data() + offset, bytes.data() + start, chunk);
    }
  }

  void add_root_file(std::string_view name, std::string_view bytes,
                     u8 attr = 0x20, bool msdos = false, bool deleted = false) {
    NameCodec codec(msdos ? Mode::MsDos : Mode::Human68k);
    const NameStruct structure = codec.encode(name);
    const u32 count = (static_cast<u32>(bytes.size()) + layout::SECTOR_SIZE - 1) /
                      layout::SECTOR_SIZE;
    const std::vector<u16> clusters = alloc(count);
    if (!bytes.empty()) {
      write_chain(clusters, bytes);
    }
    auto entry = codec.build_entry(structure, attr,
                                   clusters.empty() ? 0 : clusters.front(),
                                   static_cast<u32>(bytes.size()));
    if (deleted) {
      entry[0] = 0xE5;
    }
    const u32 offset = root_offset(first_free_root());
    std::copy(entry.begin(), entry.end(), data_.begin() + offset);
  }

  u16 add_root_dir(std::string_view name, bool msdos = false, bool deleted = false) {
    NameCodec codec(msdos ? Mode::MsDos : Mode::Human68k);
    const NameStruct structure = codec.encode(name);
    const u16 cluster = alloc(1).front();
    const u32 base = cluster_offset(cluster);
    std::fill(data_.begin() + base, data_.begin() + base + layout::SECTOR_SIZE, 0);
    const auto dot = codec.build_entry(codec.dot_struct("."), 0x10, cluster, 0);
    const auto dotdot = codec.build_entry(codec.dot_struct(".."), 0x10, 0, 0);
    std::copy(dot.begin(), dot.end(), data_.begin() + base);
    std::copy(dotdot.begin(), dotdot.end(), data_.begin() + base + layout::ENTRY_SIZE);

    auto entry = codec.build_entry(structure, 0x10, cluster, 0);
    if (deleted) {
      entry[0] = 0xE5;
    }
    const u32 offset = root_offset(first_free_root());
    std::copy(entry.begin(), entry.end(), data_.begin() + offset);
    return cluster;
  }

  void add_volume_label(std::string_view name, bool msdos = false) {
    NameCodec codec(msdos ? Mode::MsDos : Mode::Human68k);
    const NameStruct structure = codec.encode(name);
    const auto entry = codec.build_entry(structure, 0x08, 0, 0);
    const u32 offset = root_offset(first_free_root());
    std::copy(entry.begin(), entry.end(), data_.begin() + offset);
  }

  std::optional<DirEntry> find_root(std::string_view name, bool msdos = false) const {
    NameCodec codec(msdos ? Mode::MsDos : Mode::Human68k);
    const std::string target = codec.to_cp932(name);
    for (u32 index = 0; index < layout::ROOT_ENTRIES; ++index) {
      const u32 offset = root_offset(index);
      const u8 first = data_[offset];
      if (first == 0) {
        break;
      }
      if (first == 0xE5) {
        continue;
      }
      const EntryInfo info = codec.decode(
          std::span<const u8>(data_.data() + offset, layout::ENTRY_SIZE));
      if (!codec.match(info.name, target)) {
        continue;
      }
      DirEntry entry;
      entry.offset = offset;
      entry.name = info.name;
      entry.attr = info.attr;
      entry.cluster = info.cluster;
      entry.size = info.size;
      return entry;
    }
    return std::nullopt;
  }

  std::vector<u16> cluster_chain(u16 start_cluster) const {
    std::vector<u16> result;
    u16 cluster = start_cluster;
    while (cluster >= layout::FIRST_CLUSTER && cluster <= layout::MAX_CLUSTER) {
      result.push_back(cluster);
      const u16 next_cluster = fat(cluster);
      if (next_cluster < layout::FIRST_CLUSTER || next_cluster > layout::FAT_CHAIN_MAX) {
        break;
      }
      cluster = next_cluster;
    }
    return result;
  }

  void boot_pattern(std::string_view pattern) {
    std::copy(pattern.begin(), pattern.end(), data_.begin());
  }

  std::string boot_bytes(u32 length) const {
    return std::string(reinterpret_cast<const char*>(data_.data()), length);
  }

  const std::vector<u8>& data() const { return data_; }

  void write(const std::string& path) const {
    std::ofstream output(encoding::path_from_utf8(path),
                         std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(data_.data()),
                 static_cast<std::streamsize>(data_.size()));
  }

 private:
  u32 root_offset(u32 index) const {
    return layout::ROOT_START * layout::SECTOR_SIZE + index * layout::ENTRY_SIZE;
  }

  u32 first_free_root() const {
    for (u32 index = 0; index < layout::ROOT_ENTRIES; ++index) {
      const u8 first = data_[root_offset(index)];
      if (first == 0 || first == 0xE5) {
        return index;
      }
    }
    throw Error("root directory full");
  }

  std::vector<u8> data_;
};

void test_disk_image(const fs::path& base) {
  const std::string blank = (base / "blank.xdf").string();
  XdfBuilder().write(blank);

  DiskImage disk(blank);
  check("disk loads image",
        disk.byte(0) == 0 && disk.byte(1) == 0 && disk.byte(2) == 0 && disk.byte(3) == 0);
  check("disk not dirty initially", !disk.dirty());
  check("disk byte read", disk.byte(0) == 0);

  disk.set_byte(0, 0xAB);
  check("set_byte marks dirty", disk.dirty());
  check("set_byte value", disk.byte(0) == 0xAB);

  try {
    disk.transaction([&] {
      disk.set_byte(1, 0xCD);
      throw std::runtime_error("rollback");
    });
  } catch (const std::runtime_error&) {
  }
  check("transaction rollback restores bytes", disk.byte(1) == 0);
  check("transaction rollback keeps prior change", disk.byte(0) == 0xAB);
  check("transaction rollback keeps dirty", disk.dirty());

  disk.transaction([&] { disk.set_byte(2, 0xEF); });
  check("transaction commit applies change", disk.byte(2) == 0xEF);
  disk.save();
  check("save clears dirty", !disk.dirty());

  DiskImage reloaded(blank);
  check("saved bytes persist", reloaded.byte(0) == 0xAB && reloaded.byte(2) == 0xEF);

  disk.copy(0, 10, 2);
  check("copy copies region", disk.byte(10) == 0xAB && disk.byte(11) == 0);

  const std::string short_path = (base / "short.xdf").string();
  write_raw(short_path, "x");
  check_throws("short image rejected", [&] { DiskImage image(short_path); });
  check_throws("missing image rejected",
               [&] { DiskImage image((base / "missing.xdf").string()); });
}

void test_fat12(const fs::path& base) {
  const std::string blank = (base / "fat_blank.xdf").string();
  XdfBuilder().write(blank);

  DiskImage disk(blank);
  Fat12 fat(disk);
  check("fat entry 0 reserved", fat.read(0) == layout::FAT_END);
  check("fat cluster 2 free", fat.read(2) == 0);
  check("fat chain_end 0xFF8", fat.chain_end(0xFF8));
  check("fat chain_end 0xFFF", fat.chain_end(0xFFF));
  check("fat 0xFF6 not end", !fat.chain_end(0xFF6));

  const std::vector<u16> clusters = fat.alloc(3);
  check("fat alloc first free", clusters == std::vector<u16>{2, 3, 4});
  check("fat alloc links chain", fat.chain(2) == std::vector<u16>{2, 3, 4});
  check("fat alloc sets end", fat.read(4) == layout::FAT_END);
  check("fat last cluster", fat.last(2) == 4);
  check("fat chain limit", fat.chain(2, 2) == std::vector<u16>{2, 3});
  check_throws("fat short chain rejected", [&] { fat.chain(2, 5); });

  const std::string second = (base / "fat_second.xdf").string();
  XdfBuilder().write(second);
  DiskImage disk2(second);
  Fat12 fat2(disk2);
  fat2.write(2, 0x123);
  fat2.write(3, 0x456);
  fat2.write(4, 0x789);
  fat2.write(3, 0xABC);
  check("fat even neighbor preserved", fat2.read(2) == 0x123);
  check("fat odd value written", fat2.read(3) == 0xABC);
  check("fat next neighbor preserved", fat2.read(4) == 0x789);

  fat.free_chain(2);
  check("fat free_chain clears chain",
        std::all_of(clusters.begin(), clusters.end(),
                    [&](u16 cluster) { return fat.read(cluster) == 0; }));

  const u32 fat1_offset = layout::FAT1_START * layout::SECTOR_SIZE;
  const u32 fat2_offset = layout::FAT2_START * layout::SECTOR_SIZE;
  const u32 fat_size = layout::FAT_SECTORS * layout::SECTOR_SIZE;
  DiskImage disk3(second);
  Fat12 fat3(disk3);
  disk3.set_byte(fat2_offset, 0x00);
  check("fat copies differ before sync",
        !std::equal(disk3.bytes(fat1_offset, fat_size).begin(),
                    disk3.bytes(fat1_offset, fat_size).end(),
                    disk3.bytes(fat2_offset, fat_size).begin()));
  fat3.sync();
  check("fat sync makes copies equal",
        std::equal(disk3.bytes(fat1_offset, fat_size).begin(),
                   disk3.bytes(fat1_offset, fat_size).end(),
                   disk3.bytes(fat2_offset, fat_size).begin()));
}

void test_name_codec() {
  NameCodec human(Mode::Human68k);
  NameCodec msdos(Mode::MsDos);

  const NameStruct structure = human.encode("LongFileName18Char.TXT");
  check("human name8", array_string(structure.name8) == "LongFile");
  check("human ext3", array_string(structure.ext3) == "TXT");
  check("human extarea",
        array_string(structure.extarea).rfind("Name18Char", 0) == 0);

  const auto entry = human.build_entry(structure, 0x20, 5, 32);
  const EntryInfo info = human.decode(std::span<const u8>(entry));
  check("human decode name", info.name == encoding::cp932_from_utf8("LongFileName18Char.TXT"));
  check("decode cluster and size", info.cluster == 5 && info.size == 32);

  const NameStruct msdos_structure = msdos.encode("readme.txt");
  check("msdos uppercases",
        array_string(msdos_structure.name8) == "README  " &&
            array_string(msdos_structure.ext3) == "TXT");
  check("msdos extarea zero",
        array_string(msdos_structure.extarea) == std::string(10, '\0'));

  const NameStruct japanese = msdos.encode("\xE8\x8B\xB1.TXT");
  check("cp932 trail byte preserved",
        japanese.name8[0] == 0x89 && japanese.name8[1] == 0x70);
  check("cp932 case-insensitive match",
        msdos.match(msdos.to_cp932("\xE8\x8B\xB1.TXT"),
                    msdos.to_cp932("\xE8\x8B\xB1.txt")));

  const auto dot_entry = human.build_entry(human.dot_struct("."), 0x10, 7, 0);
  check("dot struct", human.decode(std::span<const u8>(dot_entry)).name == ".");

  NameStruct leading;
  leading.name8 = bytes_array<8>("\xE5" "ABC", 0x20);
  leading.ext3 = bytes_array<3>("", 0x20);
  leading.extarea.fill(0);
  const auto leading_entry = human.build_entry(leading, 0x20, 0, 0);
  check("leading 0xE5 encoded", leading_entry[0] == 0x05);
  check("leading 0xE5 decoded",
        human.decode(std::span<const u8>(leading_entry)).name[0] ==
            static_cast<char>(0xE5));

  check_throws("human long body rejected",
               [&] { human.encode("ABCDEFGHIJKLMNOPQRS.TXT"); });
  check_throws("msdos long body rejected",
               [&] { msdos.encode("TOOLONGNAME.TXT"); });
  check_throws("space in name rejected", [&] { human.encode("a b.txt"); });
  check_throws("wildcard rejected", [&] { human.encode("bad*.txt"); });
  check_throws("dot name rejected", [&] { human.encode("."); });
  check_throws("dotdot name rejected", [&] { human.encode(".."); });
  check("human matching is case-insensitive",
        human.match(human.to_cp932("Readme.TXT"), human.to_cp932("README.txt")));
}

void test_directory(const fs::path& base) {
  const std::string blank = (base / "dir_blank.xdf").string();
  XdfBuilder().write(blank);

  DiskImage disk(blank);
  Fat12 fat(disk);
  NameCodec human(Mode::Human68k);
  Directory directory(disk, fat, human);

  const NameStruct structure = human.encode("A.TXT");
  const u16 cluster = fat.alloc(1).front();
  disk.fill(Directory::cluster_offset(cluster), layout::SECTOR_SIZE, 0);
  directory.add(0, structure, 0x20, cluster, 3);

  const auto found = directory.find(0, "a.txt");
  check("directory find case-insensitive", found.has_value());
  check("directory entry name", found && found->name == "A.TXT");
  check("directory entry cluster and size",
        found && found->cluster == cluster && found->size == 3);
  const auto listed = directory.entries(0);
  check("directory entries list",
        listed.size() == 1 && listed.front().name == "A.TXT");

  directory.update(found->offset, cluster, 99);
  const auto updated = directory.find(0, "A.TXT");
  check("directory update size", updated && updated->size == 99);

  directory.mark_deleted(updated->offset);
  check("directory deleted not found", !directory.find(0, "A.TXT").has_value());
  check("directory deleted not listed", directory.entries(0).empty());

  NameCodec msdos(Mode::MsDos);
  Directory msdos_directory(disk, fat, msdos);
  const NameStruct first = human.encode("LongFileNameA.TXT");
  const NameStruct second = human.encode("LongFileNameB.TXT");
  const u16 first_cluster = fat.alloc(1).front();
  const u16 second_cluster = fat.alloc(1).front();
  directory.add(0, first, 0x20, first_cluster, 0);
  directory.add(0, second, 0x20, second_cluster, 0);
  check_throws("directory ambiguous name rejected",
               [&] { msdos_directory.find(0, "LongFile.TXT"); });

  const std::string blank2 = (base / "dir_blank2.xdf").string();
  XdfBuilder().write(blank2);
  DiskImage disk2(blank2);
  Fat12 fat2(disk2);
  Directory directory2(disk2, fat2, human);

  const u16 dir_cluster = fat2.alloc(1).front();
  const u32 dir_base = Directory::cluster_offset(dir_cluster);
  disk2.fill(dir_base, layout::SECTOR_SIZE, 0);
  const auto dot = human.build_entry(human.dot_struct("."), 0x10, dir_cluster, 0);
  const auto dotdot = human.build_entry(human.dot_struct(".."), 0x10, 0, 0);
  disk2.write_bytes(dir_base, std::span<const u8>(dot));
  disk2.write_bytes(dir_base + layout::ENTRY_SIZE, std::span<const u8>(dotdot));
  check("directory empty", directory2.empty(dir_cluster));

  for (int index = 0; index < 33; ++index) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "E%02d.BIN", index);
    const NameStruct child = human.encode(buffer);
    directory2.add(dir_cluster, child, 0x20, 0, 0);
  }
  check("directory extends cluster", fat2.chain(dir_cluster).size() == 2);
  check("directory no longer empty", !directory2.empty(dir_cluster));
  check("extended directory finds last entry",
        directory2.find(dir_cluster, "E32.BIN").has_value());
}

void test_file_system(const fs::path& base) {
  const std::string path = (base / "fs_fixture.xdf").string();
  XdfBuilder builder;
  builder.add_root_file("A.TXT", "abc");
  builder.add_root_dir("SUB");
  builder.write(path);

  DiskImage disk(path);
  Fat12 fat(disk);
  NameCodec codec(Mode::Human68k);
  Directory directory(disk, fat, codec);
  FileSystem file_system(disk, fat, directory, codec);

  check("parse absolute path",
        file_system.parse_path("/SUB/./A.TXT") ==
            std::vector<std::string>{"SUB", "A.TXT"});
  check("parse parent component",
        file_system.parse_path("A/../B") == std::vector<std::string>{"B"});
  check("parse clamps above root",
        file_system.parse_path("../../A") == std::vector<std::string>{"A"});
  check_throws("parse rejects empty", [&] { file_system.parse_path(""); });
  check_throws("parse rejects drive letter", [&] { file_system.parse_path("A:foo"); });
  check("display path", file_system.display_path("SUB/..") == "/");

  const auto entries = file_system.list("/");
  check("list root sorted",
        entries.size() == 2 && entries[0].name == "A.TXT" &&
            entries[1].name == "SUB");

  const auto sub = directory.find(0, "SUB");
  check("resolve directory", sub && file_system.resolve_dir("SUB") == sub->cluster);
  const auto resolved = file_system.resolve_entry("A.TXT");
  check("read file", file_system.read(resolved.second) == "abc");
  check("lookup missing returns empty", !file_system.lookup_entry("NOPE.TXT").has_value());
  check_throws("resolve missing throws",
               [&] { file_system.resolve_entry("NOPE.TXT"); });
}

}  // namespace

int main() {
  const fs::path base = fs::temp_directory_path() / "hudisk_cpp_unit";
  std::error_code error;
  fs::remove_all(base, error);
  fs::create_directories(base);

  try {
    test_disk_image(base);
    test_fat12(base);
    test_name_codec();
    test_directory(base);
    test_file_system(base);
  } catch (const std::exception& exception) {
    std::cout << "\nERROR: " << exception.what() << "\n";
    ++failures;
  }

  fs::remove_all(base, error);
  std::cout << "\n" << checks << " checks, " << failures << " failures\n";
  return failures == 0 ? 0 : 1;
}
