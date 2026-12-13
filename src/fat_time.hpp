//
// HuDiskImage - fat_time.hpp
//
// システム時刻をFATディレクトリエントリの日付・時刻形式へ変換する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <ctime>

#include "types.hpp"

namespace hudisk {

// FATディレクトリエントリで使う16ビット時刻と日付。
struct FatTimestamp {
  u16 time;
  u16 date;
};

// tmの日時をFATのビット配置へ変換する。
FatTimestamp fat_time_encode(const std::tm& value);
FatTimestamp fat_time_encode_now();

}  // namespace hudisk
