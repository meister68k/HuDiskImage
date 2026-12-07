#include "host_fs.hpp"

#include <filesystem>
#include <fstream>
#include <ios>
#include <system_error>

#include "encoding.hpp"
#include "error.hpp"

namespace hudisk::host_fs {

std::string read(const std::string& utf8_path) {
  std::ifstream input(encoding::path_from_utf8(utf8_path), std::ios::binary);
  if (!input) {
    throw Error("cannot open file: " + utf8_path);
  }

  input.seekg(0, std::ios::end);
  const std::streamoff size = input.tellg();
  if (size < 0) {
    throw Error("cannot open file: " + utf8_path);
  }

  std::string data(static_cast<std::size_t>(size), '\0');
  input.seekg(0, std::ios::beg);
  if (size > 0) {
    input.read(data.data(), static_cast<std::streamsize>(size));
    if (!input) {
      throw Error("cannot open file: " + utf8_path);
    }
  }
  return data;
}

void write(const std::string& utf8_path, std::string_view data) {
  std::ofstream output(encoding::path_from_utf8(utf8_path),
                       std::ios::binary | std::ios::trunc);
  if (!output) {
    throw Error("cannot write file: " + utf8_path);
  }
  if (!data.empty()) {
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
  }
  if (!output) {
    throw Error("cannot write file: " + utf8_path);
  }
}

std::string basename(const std::string& utf8_path) {
  std::size_t position = std::string::npos;
  for (std::size_t index = 0; index < utf8_path.size(); ++index) {
    const char character = utf8_path[index];
    if (character == '/' || character == '\\') {
      position = index;
    }
  }

  std::string result = position == std::string::npos
                           ? utf8_path
                           : utf8_path.substr(position + 1);
  if (result.empty()) {
    throw Error("invalid file name");
  }
  return result;
}

std::string name_from_cp932(std::string_view stored) {
  try {
    return encoding::utf8_from_cp932(stored);
  } catch (const Error&) {
    return std::string(stored);
  }
}

std::string join(const std::string& directory, const std::string& name) {
  if (directory.empty()) {
    return name;
  }
  const char last = directory.back();
  if (last == '/' || last == '\\') {
    return directory + name;
  }
  return directory + "/" + name;
}

bool is_directory(const std::string& utf8_path) {
  std::error_code error;
  return std::filesystem::is_directory(encoding::path_from_utf8(utf8_path), error);
}

}  // namespace hudisk::host_fs
