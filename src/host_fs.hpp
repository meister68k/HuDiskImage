#pragma once

#include <string>
#include <string_view>

namespace hudisk::host_fs {

std::string read(const std::string& utf8_path);
void write(const std::string& utf8_path, std::string_view data);

std::string basename(const std::string& utf8_path);
std::string name_from_cp932(std::string_view stored);
std::string join(const std::string& directory, const std::string& name);
bool is_directory(const std::string& utf8_path);

}  // namespace hudisk::host_fs
