#include "commands.hpp"

#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "dir_entry.hpp"
#include "error.hpp"
#include "file_system.hpp"
#include "host_fs.hpp"

namespace hudisk::commands {

namespace {

std::string pad_right(const std::string& text, std::size_t width) {
  if (text.size() >= width) {
    return text;
  }
  return text + std::string(width - text.size(), ' ');
}

std::string size_prefix(u32 size) {
  std::string text = std::to_string(size);
  if (text.size() < 14) {
    text = std::string(14 - text.size(), ' ') + text;
  }
  return text + " ";
}

bool ends_with_separator(const std::string& text) {
  if (text.empty()) {
    return false;
  }
  const char last = text.back();
  return last == '/' || last == '\\';
}

}  // namespace

void Ls::execute(const std::vector<std::string>& args) {
  const std::string path = args.empty() ? std::string("/") : args.front();
  const std::vector<DirEntry> entries = fs_.list(path);

  out_ << "Directory of " << fs_.display_path(path) << "\n\n";
  for (const DirEntry& entry : entries) {
    std::string prefix;
    if (entry.directory()) {
      prefix = pad_right("<DIR>", 15);
    } else if (entry.volume()) {
      prefix = pad_right("<VOL>", 15);
    } else {
      prefix = size_prefix(entry.size);
    }
    out_.write(prefix.data(), static_cast<std::streamsize>(prefix.size()));
    out_.write(entry.name.data(), static_cast<std::streamsize>(entry.name.size()));
    out_.put('\n');
  }
}

void Put::execute(const std::vector<std::string>& args) {
  const std::string data = host_fs::read(args[0]);
  const std::string host_base = host_fs::basename(args[0]);

  if (args.size() < 2) {
    fs_.create_or_overwrite(0, host_base, data);
    return;
  }

  const std::string& image_path = args[1];
  if (ends_with_separator(image_path)) {
    const u16 parent = fs_.resolve_dir(image_path);
    fs_.create_or_overwrite(parent, host_base, data);
    return;
  }

  const auto entry = fs_.lookup_entry(image_path);
  if (entry) {
    if (entry->directory()) {
      fs_.create_or_overwrite(entry->cluster, host_base, data);
    } else if (entry->volume()) {
      throw Error("cannot overwrite volume label");
    } else {
      fs_.overwrite(*entry, data);
    }
    return;
  }

  std::vector<std::string> components = fs_.parse_path(image_path);
  const std::string name = components.back();
  components.pop_back();
  const u16 parent = fs_.resolve_dir_from_components(components);
  fs_.create_or_overwrite(parent, name, data);
}

void Get::execute(const std::vector<std::string>& args) {
  const auto resolved = fs_.resolve_entry(args[0]);
  const DirEntry& entry = resolved.second;
  if (entry.directory()) {
    throw Error("is a directory");
  }
  if (entry.volume()) {
    throw Error("cannot get volume label");
  }

  const std::string data = fs_.read(entry);
  const std::string stored = host_fs::name_from_cp932(entry.name);

  std::string destination;
  if (args.size() < 2) {
    destination = stored;
  } else if (host_fs::is_directory(args[1])) {
    destination = host_fs::join(args[1], stored);
  } else {
    destination = args[1];
  }
  host_fs::write(destination, data);
}

void Cat::execute(const std::vector<std::string>& args) {
  std::vector<std::string> buffers;
  buffers.reserve(args.size());
  for (const std::string& path : args) {
    const auto resolved = fs_.resolve_entry(path);
    const DirEntry& entry = resolved.second;
    if (entry.directory()) {
      throw Error("is a directory: " + path);
    }
    if (entry.volume()) {
      throw Error("cannot read volume label: " + path);
    }
    buffers.push_back(fs_.read(entry));
  }

  for (const std::string& buffer : buffers) {
    if (!buffer.empty()) {
      out_.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    }
  }
}

void Mkdir::execute(const std::vector<std::string>& args) {
  fs_.mkdir(args[0]);
}

void Rmdir::execute(const std::vector<std::string>& args) {
  fs_.rmdir(args[0]);
}

void Rm::execute(const std::vector<std::string>& args) {
  fs_.rm(args[0]);
}

namespace {

using Factory = std::unique_ptr<Command> (*)(FileSystem&, std::ostream&);

struct Spec {
  Factory factory;
  usize min_args;
  std::optional<usize> max_args;
  bool write;
  bool per_arg;
};

std::unique_ptr<Command> make_ls(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Ls>(fs, out);
}

std::unique_ptr<Command> make_put(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Put>(fs, out);
}

std::unique_ptr<Command> make_get(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Get>(fs, out);
}

std::unique_ptr<Command> make_cat(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Cat>(fs, out);
}

std::unique_ptr<Command> make_mkdir(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Mkdir>(fs, out);
}

std::unique_ptr<Command> make_rmdir(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Rmdir>(fs, out);
}

std::unique_ptr<Command> make_rm(FileSystem& fs, std::ostream& out) {
  return std::make_unique<Rm>(fs, out);
}

const std::unordered_map<std::string, Spec>& command_specs() {
  static const std::unordered_map<std::string, Spec> table = {
      {"ls", Spec{make_ls, 0, std::optional<usize>(1), false, false}},
      {"put", Spec{make_put, 1, std::optional<usize>(2), true, false}},
      {"get", Spec{make_get, 1, std::optional<usize>(2), false, false}},
      {"cat", Spec{make_cat, 1, std::nullopt, false, false}},
      {"mkdir", Spec{make_mkdir, 1, std::nullopt, true, true}},
      {"rmdir", Spec{make_rmdir, 1, std::nullopt, true, true}},
      {"rm", Spec{make_rm, 1, std::nullopt, true, true}},
  };
  return table;
}

}  // namespace

Runner::Runner(FileSystem& fs, std::ostream& out) : fs_(fs), out_(out) {}

void Runner::run(const std::string& command,
                 const std::vector<std::string>& args) {
  const auto& table = command_specs();
  const auto iterator = table.find(command);
  if (iterator == table.end()) {
    throw UsageError();
  }

  const Spec& spec = iterator->second;
  if (args.size() < spec.min_args) {
    throw UsageError();
  }
  if (spec.max_args && args.size() > *spec.max_args) {
    throw UsageError();
  }

  std::unique_ptr<Command> command_object = spec.factory(fs_, out_);
  if (!spec.write) {
    command_object->execute(args);
    return;
  }

  if (spec.per_arg) {
    for (const std::string& arg : args) {
      fs_.transaction([&] {
        const std::vector<std::string> single{arg};
        command_object->execute(single);
      });
      fs_.flush();
    }
  } else {
    fs_.transaction([&] { command_object->execute(args); });
    fs_.flush();
  }
}

}  // namespace hudisk::commands
