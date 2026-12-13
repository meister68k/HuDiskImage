//
// HuDiskImage - types.hpp
//
// ディスク形式で扱う固定幅整数と、バイト列用コンテナの別名
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hudisk {

// ディスク形式で扱う固定幅整数と、バイト列用コンテナの別名。
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using usize = std::size_t;

using Bytes = std::vector<u8>;

}  // namespace hudisk
