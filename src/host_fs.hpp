//
// HuDiskImage - host_fs.hpp
//
// ホストファイルのバイナリ入出力と、ホストパス・ファイル名の処理を行う。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <string>
#include <string_view>

namespace hudisk::host_fs {

// ホストファイルのバイナリI/O、パス分解、CP932名の表示を提供する。
std::string read(const std::string& utf8_path);
void write(const std::string& utf8_path, std::string_view data);

std::string basename(const std::string& utf8_path);
std::string name_from_cp932(std::string_view stored);
std::string join(const std::string& directory, const std::string& name);
bool is_directory(const std::string& utf8_path);

}  // namespace hudisk::host_fs
