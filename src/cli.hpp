//
// HuDiskImage - cli.hpp
//
// コマンドラインオプション、イメージ形式の判定、コマンド実行をまとめる。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <string>
#include <vector>

namespace hudisk::cli {

// mainから受け取った引数列を解析し、コマンドの終了コードを返す。
int run(const std::vector<std::string>& arguments);

}  // namespace hudisk::cli
