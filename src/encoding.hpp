#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hudisk::encoding {

void set_stdout_binary();

std::string cp932_from_utf8(std::string_view utf8);
std::string utf8_from_cp932(std::string_view cp932);

std::filesystem::path path_from_utf8(std::string_view utf8);

#ifdef _WIN32
std::string utf8_from_wide(std::wstring_view wide);
std::vector<std::string> command_line_arguments();
#endif

}  // namespace hudisk::encoding
