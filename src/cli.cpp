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

#include <algorithm>
#include <charconv>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "commands.hpp"
#include "directory.hpp"
#include "disk_image.hpp"
#include "error.hpp"
#include "fat12.hpp"
#include "file_system.hpp"
#include "hdd_image.hpp"
#include "host_fs.hpp"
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

void print_help() {
  std::cout << "HuDiskImage " << HUDISK_VERSION << "\n"
            << "使い方:\n"
            << "  HuDiskImage [OPTIONS] IMAGE [OPTIONS] COMMAND [ARGS...]\n\n"
            << "オプション（IMAGEの前後、COMMANDより前に指定）:\n"
            << "  --msdos          MS-DOS互換の8.3ファイル名を使用\n"
            << "  --pc98           IMAGEをPC-98 NHD HDDとして扱う\n"
            << "  --partition N    HDDの対象パーティションを選択（既定値: 1）\n"
            << "  --version        バージョンを表示\n"
            << "  --help           このヘルプを表示\n\n"
            << "コマンド:\n"
            << "  ls [DIR]                  ディレクトリ内容を表示（省略時はルート）\n"
            << "  put FILE [IMAGE_PATH]     ファイルを追加・上書き\n"
            << "  get PATH [DEST]           ファイルを取り出す\n"
            << "  cat PATH...               ファイル内容を標準出力へ出力\n"
            << "  mkdir DIR...              ディレクトリを作成\n"
            << "  rmdir DIR...              空のディレクトリを削除\n"
            << "  rm PATH...                ファイルを削除\n"
            << "  format                    X68000 SASIパーティションをFAT16で初期化（内容消去）\n"
            << "  xdf2hdf XDF_IMAGE         XDF内容を既存HDDへ追加\n"
            << "  mbr IPL_FILE              先頭1024バイトへIPLを書き込む（XDF／SASI HDD）\n"
            << "  partipl IPL_FILE [--bpb]  パーティション先頭1024バイトへIPLを書き込む（.HDF）\n"
            << "  _b_read START [LENGTH]    指定セクタをバイナリで標準出力へ出力\n\n"
            << "使用例:\n"
            << "  HuDiskImage disk.xdf ls\n"
            << "  HuDiskImage --partition 1 disk.hdf format\n"
            << "  HuDiskImage disk.hdf xdf2hdf floppy.xdf\n"
            << "  HuDiskImage disk.hdf mbr ipl.bin\n"
            << "  HuDiskImage --partition 1 disk.hdf partipl ipl.bin --bpb\n";
}

bool has_extension(const std::string& path, std::string_view extension) {
  // ディレクトリ名ではなく末尾の拡張子だけをASCII大文字小文字無視で比べる。
  const usize separator = path.find_last_of("/\\");
  const usize dot = path.find_last_of('.');
  if (dot == std::string::npos || (separator != std::string::npos && dot < separator) ||
      path.size() - dot != extension.size()) {
    return false;
  }
  for (usize i = 0; i < extension.size(); ++i) {
    char value = path[dot + i];
    if (value >= 'a' && value <= 'z') value = static_cast<char>(value - 'a' + 'A');
    if (value != extension[i]) return false;
  }
  return true;
}

bool has_nhd_extension(const std::string& path) {
  return has_extension(path, ".NHD");
}

bool has_hdf_extension(const std::string& path) {
  return has_extension(path, ".HDF");
}

bool has_sasi_signature(const DiskImage& disk) {
  // Human68kパーティションテーブルの先頭にある形式識別子を調べる。
  constexpr u32 offset = layout::HDD_PARTITION_TABLE_OFFSET;
  return disk.size() >= offset + 4 && disk.byte(offset) == 'X' &&
         disk.byte(offset + 1) == '6' && disk.byte(offset + 2) == '8' &&
         disk.byte(offset + 3) == 'K';
}

Bytes read_ipl(const std::string& path_utf8) {
  // IPLは1024バイト固定とし、mbrとpartiplで共通に検査する。
  const std::string data = host_fs::read(path_utf8);
  if (data.size() != layout::IPL_SIZE) {
    throw Error("IPL file must be exactly 1024 bytes");
  }
  return Bytes(data.begin(), data.end());
}

void write_ipl(DiskImage& disk, const std::string& path_utf8) {
  const Bytes ipl = read_ipl(path_utf8);
  disk.transaction([&] { disk.write_bytes(0, std::span<const u8>(ipl)); });
  disk.save();
}

u32 parse_number(std::string_view text) {
  // 0x接頭辞があれば16進数、それ以外は10進数として読み取る。
  const bool hexadecimal = text.size() > 2 && text[0] == '0' &&
                           (text[1] == 'x' || text[1] == 'X');
  const std::string_view digits = hexadecimal ? text.substr(2) : text;
  if (digits.empty()) {
    throw UsageError();
  }
  u32 value = 0;
  const auto parsed = std::from_chars(
      digits.data(), digits.data() + digits.size(), value,
      hexadecimal ? 16 : 10);
  if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size()) {
    throw UsageError();
  }
  return value;
}

struct SectorRegion {
  u32 offset;
  u32 sector_size;
  u32 sector_count;
};

SectorRegion sector_region(const DiskImage& disk, bool pc98_image) {
  // 各形式のセクタ長に合わせ、読み出し可能なセクタ数を求める。
  constexpr u32 NHD_SECTOR_SIZE = 512;
  if (pc98_image) {
    const u32 offset = pc98_data_offset(disk);
    const u32 data_size = static_cast<u32>(disk.size()) - offset;
    return {offset, NHD_SECTOR_SIZE, data_size / NHD_SECTOR_SIZE};
  }
  if (disk.size() == layout::IMAGE_SIZE) {
    return {0, layout::SECTOR_SIZE, layout::SECTOR_COUNT};
  }
  if (disk.size() % layout::HDD_RECORD_SIZE != 0) {
    throw Error("invalid HDD image size");
  }
  return {0, layout::HDD_RECORD_SIZE,
          static_cast<u32>(disk.size() / layout::HDD_RECORD_SIZE)};
}

}  // namespace

int run(const std::vector<std::string>& arguments) {
  try {
    // ヘルプは引数なし、または引数列のどこかに明示された場合に表示する。
    if (arguments.empty() ||
        std::find(arguments.begin(), arguments.end(), "--help") != arguments.end()) {
      print_help();
      return 0;
    }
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
        (command == "mbr" && command_args.size() != 1) ||
        (command == "partipl" &&
         (command_args.empty() || command_args.size() > 2)) ||
        (command == "_b_read" &&
         (command_args.empty() || command_args.size() > 2)) ||
        (command == "format" && !command_args.empty())) {
      throw UsageError();
    }

    // 拡張子と明示指定でNHDを選び、それ以外はベタイメージの特徴で判定する。
    const bool pc98_image = pc98 || has_nhd_extension(image);
    DiskImage disk(image, true);
    const bool x68_image = !pc98_image &&
        (partition.has_value() || has_sasi_signature(disk) || disk.size() >= HDD_DETECT_SIZE);
    const bool hdd_image = pc98_image || x68_image;
    if (command == "_b_read") {
      const u32 start = parse_number(command_args[0]);
      const u32 length =
          command_args.size() == 2 ? parse_number(command_args[1]) : 1;
      const SectorRegion region = sector_region(disk, pc98_image);
      if (start > region.sector_count ||
          length > region.sector_count - start) {
        throw Error("sector range out of image");
      }
      const u32 byte_count = length * region.sector_size;
      if (byte_count != 0) {
        const u32 offset = region.offset + start * region.sector_size;
        const std::span<const u8> data = disk.bytes(offset, byte_count);
        std::cout.write(reinterpret_cast<const char*>(data.data()),
                        static_cast<std::streamsize>(data.size()));
      }
      return 0;
    }
    if (command == "mbr") {
      if (pc98_image) {
        throw Error("mbr does not support PC-98 NHD images");
      }
      if (disk.size() != layout::IMAGE_SIZE && !has_sasi_signature(disk)) {
        throw Error("mbr requires an XDF or X68000 SASI HDD image");
      }
      write_ipl(disk, command_args.front());
      return 0;
    }
    if (command == "partipl") {
      if (pc98_image || !has_hdf_extension(image)) {
        throw Error("partipl requires a .HDF image");
      }
      if (!partition) {
        partition = 1;
      }
      if (*partition > layout::HDD_PARTITION_COUNT) {
        throw UsageError();
      }

      bool write_bpb = false;
      std::string ipl_path;
      for (const std::string& argument : command_args) {
        if (argument == "--bpb") {
          if (write_bpb) throw UsageError();
          write_bpb = true;
        } else if (ipl_path.empty()) {
          ipl_path = argument;
        } else {
          throw UsageError();
        }
      }
      if (ipl_path.empty()) throw UsageError();

      const Bytes ipl = read_ipl(ipl_path);
      disk.transaction([&] {
        write_partition_ipl(disk, *partition, std::span<const u8>(ipl),
                            write_bpb);
      });
      disk.save();
      return 0;
    }
    if (command == "xdf2hdf" && !hdd_image) {
      throw Error("xdf2hdf requires an existing HDD image");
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
      const NameCodec source_codec(Mode::Human68k);
      Directory source_directory(source_disk, source_fat, source_codec);
      FileSystem source_file_system(source_disk, source_fat, source_directory,
                                    source_codec);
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
