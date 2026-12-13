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

namespace hudisk::cli {

namespace {

constexpr const char* USAGE =
    "usage: HuDiskImage [--msdos] [--pc98] [--partition N] IMAGE COMMAND [ARGS...]";

}  // namespace

int run(const std::vector<std::string>& arguments) {
  try {
    std::vector<std::string> args = arguments;
    bool msdos = false;
    bool pc98 = false;
    std::optional<u32> partition;

    while (!args.empty() && args.front().rfind("--", 0) == 0) {
      const std::string option = args.front();
      args.erase(args.begin());
      if (option == "--msdos" && !msdos) {
        msdos = true;
      } else if (option == "--pc98" && !pc98) {
        pc98 = true;
      } else if (option == "--partition" && !partition && !args.empty()) {
        u32 number = 0;
        const std::string& value = args.front();
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            number == 0 || number > 16) {
          throw UsageError();
        }
        partition = number;
        args.erase(args.begin());
      } else {
        throw UsageError();
      }
    }

    if (args.size() < 2) {
      throw UsageError();
    }
    if ((pc98 && !partition) || (!pc98 && partition && *partition > layout::HDD_PARTITION_COUNT)) {
      throw UsageError();
    }
    msdos = msdos || pc98;

    const std::string image = args[0];
    const std::string command = args[1];
    const std::vector<std::string> command_args(args.begin() + 2, args.end());

    DiskImage disk(image, partition.has_value());
    VolumeLayout volume;
    if (partition) {
      volume = pc98 ? pc98_hdd_volume(disk, *partition) : hdd_volume(disk, *partition);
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
