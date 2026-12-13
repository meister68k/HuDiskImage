//
// HuDiskImage - error.hpp
//
// エラー出力
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <stdexcept>
#include <string>

namespace hudisk {

// 利用者へ表示する処理エラーと、usage表示に使う引数エラー。
class Error : public std::runtime_error {
 public:
  explicit Error(const std::string& message) : std::runtime_error(message) {}
};

class UsageError : public std::exception {};

}  // namespace hudisk
