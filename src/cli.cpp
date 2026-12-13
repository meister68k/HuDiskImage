//
// HuDiskImage - cli.cpp
//
// コマンドラインオプション、イメージ形式の判定、コマンド実行をまとめる。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "cli.hpp"

#include <charconv>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "commands.hpp"
#include "directory.hpp"
#include "disk_image.hpp"
#include "error.hpp"
#include "fat12.hpp"
#include "file_system.hpp"
#include "hdd_image.hpp"
#include "layout.hpp"
#include "name_codec.hpp"
#include "pc98_image.hpp"
#include "version.hpp"

namespace hudisk::cli {

namespace {

// イメージ形式の判定に使う容量境界と識別子検査をまとめる。
constexpr const char* USAGE =
    "usage: HuDiskImage [OPTIONS] IMAGE [OPTIONS] COMMAND [ARGS...]";
constexpr u32 HDD_DETECT_SIZE = 3'000'000;

bool has_nhd_extension(const std::string& path) {
  // ディレクトリ名ではなく末尾の拡張子だけをASCII大文字小文字無視で比べる。
  const usize separator = path.find_last_of("/\\");
  const usize dot = path.find_last_of('.');
  if (dot == std::string::npos || (separator != std::string::npos && dot < separator) ||
      path.size() - dot != 4) {
    return false;
  }
  constexpr char extension[] = ".NHD";
  for (usize i = 0; i < 4; ++i) {
    char value = path[dot + i];
    if (value >= 'a' && value <= 'z') value = static_cast<char>(value - 'a' + 'A');
    if (value != extension[i]) return false;
  }
  return true;
}

bool has_sasi_signature(const DiskImage& disk) {
  // Human68kパーティションテーブルの先頭にある形式識別子を調べる。
  constexpr u32 offset = layout::HDD_PARTITION_TABLE_OFFSET;
  return disk.size() >= offset + 4 && disk.byte(offset) == 'X' &&
         disk.byte(offset + 1) == '6' && disk.byte(offset + 2) == '8' &&
         disk.byte(offset + 3) == 'K';
}

}  // namespace

int run(const std::vector<std::string>& arguments) {
  try {
    // バージョン表示はイメージやサブコマンドを必要としない単独オプション。
    if (arguments.size() == 1 && arguments.front() == "--version") {
      std::cout << "HuDiskImage " << HUDISK_VERSION << "\n";
      return 0;
    }

    bool msdos = false;
    bool pc98 = false;
    std::optional<u32> partition;
    usize index = 0;
    // IMAGEの前後に置かれたオプションを、同じ規則で一つずつ読む。
    const auto parse_option = [&]() {
      if (index >= arguments.size()) return false;
      const std::string& option = arguments[index];
      if (option == "--msdos" && !msdos) {
        msdos = true;
        ++index;
      } else if (option == "--pc98" && !pc98) {
        pc98 = true;
        ++index;
      } else if (option == "--partition" && !partition && index + 1 < arguments.size()) {
        u32 number = 0;
        const std::string& value = arguments[index + 1];
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            number == 0 || number > 16) {
          throw UsageError();
        }
        partition = number;
        index += 2;
      } else {
        return false;
      }
      return true;
    };

    while (parse_option()) {}
    if (index >= arguments.size() || arguments[index].rfind("--", 0) == 0) {
      throw UsageError();
    }
    const std::string image = arguments[index++];
    while (parse_option()) {}
    if (index >= arguments.size() || arguments[index].rfind("-", 0) == 0) {
      throw UsageError();
    }
    const std::string command = arguments[index++];
    const std::vector<std::string> command_args(arguments.begin() + index, arguments.end());
    if ((command == "xdf2hdf" && command_args.size() != 1) ||
        (command == "format" && !command_args.empty())) {
      throw UsageError();
    }

    // 拡張子と明示指定でNHDを選び、それ以外はベタイメージの特徴で判定する。
    const bool pc98_image = pc98 || has_nhd_extension(image);
    DiskImage disk(image, true);
    const bool x68_image = !pc98_image &&
        (partition.has_value() || has_sasi_signature(disk) || disk.size() >= HDD_DETECT_SIZE);
    const bool hdd_image = pc98_image || x68_image;
    if (command == "xdf2hdf" && (!x68_image || pc98_image)) {
      throw Error("xdf2hdf requires an existing X68000 SASI HDD image");
    }
    // HDDのパーティション番号を省略した場合は先頭のパーティションを使う。
    if (hdd_image && !partition) partition = 1;
    if (partition && *partition > (pc98_image ? 16u : layout::HDD_PARTITION_COUNT)) {
      throw UsageError();
    }
    if (command == "format") {
      if (!x68_image || pc98_image) {
        throw Error("format requires an existing X68000 SASI HDD image");
      }
      disk.transaction([&] { format_human68k_partition(disk, *partition); });
      disk.save();
      std::cout << "Formatted Human68k FAT16 partition " << *partition << ".\n";
      return 0;
    }
    msdos = msdos || pc98_image;

    VolumeLayout volume;
    if (hdd_image) {
      volume = pc98_image ? pc98_hdd_volume(disk, *partition) : hdd_volume(disk, *partition);
    } else {
      if (disk.size() != layout::IMAGE_SIZE) {
        throw Error("invalid image size: " + std::to_string(disk.size()));
      }
      volume = layout::floppy_volume();
    }
    Fat12 fat(disk, volume);
    NameCodec codec(msdos ? Mode::MsDos : Mode::Human68k);
    Directory directory(disk, fat, codec, volume);
    FileSystem file_system(disk, fat, directory, codec, volume);
    if (command == "xdf2hdf") {
      DiskImage source_disk(command_args.front());
      Fat12 source_fat(source_disk);
      Directory source_directory(source_disk, source_fat, codec);
      FileSystem source_file_system(source_disk, source_fat, source_directory, codec);
      file_system.transaction([&] { file_system.import_xdf(source_file_system); });
      file_system.flush();
      return 0;
    }
    commands::Runner runner(file_system);
    runner.run(command, command_args);
    return 0;
  } catch (const UsageError&) {
    std::cerr << USAGE << "\n";
    return 2;
  } catch (const Error& error) {
    std::cerr << "HuDiskImage: " << error.what() << "\n";
    return 1;
  } catch (const std::exception& error) {
    std::cerr << "HuDiskImage: " << error.what() << "\n";
    return 1;
  }
}

}  // namespace hudisk::cli
