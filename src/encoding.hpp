//
// HuDiskImage - encoding.hpp
//
// Windowsとiconv環境の文字コード変換、およびUTF-8パス処理を提供する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hudisk::encoding {

// ホストOSごとの文字コード変換とUTF-8パス処理をまとめる。
void set_stdout_binary();

std::string cp932_from_utf8(std::string_view utf8);
std::string utf8_from_cp932(std::string_view cp932);

std::filesystem::path path_from_utf8(std::string_view utf8);

#ifdef _WIN32
std::string utf8_from_wide(std::wstring_view wide);
std::vector<std::string> command_line_arguments();
#endif

}  // namespace hudisk::encoding
