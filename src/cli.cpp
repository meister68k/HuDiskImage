#include "cli.hpp"

#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "commands.hpp"
#include "directory.hpp"
#include "disk_image.hpp"
#include "error.hpp"
#include "fat12.hpp"
#include "file_system.hpp"
#include "name_codec.hpp"

namespace hudisk::cli {

namespace {

constexpr const char* USAGE =
    "usage: HuDiskImage [--msdos] IMAGE COMMAND [ARGS...]";

}  // namespace

int run(const std::vector<std::string>& arguments) {
  try {
    std::vector<std::string> args = arguments;
    bool msdos = false;

    if (!args.empty() && args.front() == "--msdos") {
      msdos = true;
      args.erase(args.begin());
    } else if (!args.empty() && args.front().rfind("--", 0) == 0) {
      throw UsageError();
    }

    if (args.size() < 2) {
      throw UsageError();
    }

    const std::string image = args[0];
    const std::string command = args[1];
    const std::vector<std::string> command_args(args.begin() + 2, args.end());

    DiskImage disk(image);
    Fat12 fat(disk);
    NameCodec codec(msdos ? Mode::MsDos : Mode::Human68k);
    Directory directory(disk, fat, codec);
    FileSystem file_system(disk, fat, directory, codec);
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
