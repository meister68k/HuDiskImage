//
// HuDiskImage - dir_entry.hpp
//
// ディレクトリエントリ構造体
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <string>

#include "types.hpp"

namespace hudisk {

// ディレクトリエントリから取り出した名前と、所在・属性・内容情報。
struct DirEntry {
  u32 offset = 0;
  std::string name;
  u8 attr = 0;
  u16 time = 0;
  u16 date = 0;
  u16 cluster = 0;
  u32 size = 0;

  bool directory() const { return (attr & 0x10) != 0; }
  bool volume() const { return (attr & 0x08) != 0; }
};

}  // namespace hudisk
