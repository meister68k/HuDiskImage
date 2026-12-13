//
// HuDiskImage - fat_time.cpp
//
// システム時刻をFATディレクトリエントリの日付・時刻形式へ変換する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "fat_time.hpp"

#include <ctime>

namespace hudisk {

// FAT日時の年・月日・時分秒フィールドへ値を詰める。
FatTimestamp fat_time_encode(const std::tm& value) {
  int year = value.tm_year + 1900 - 1980;
  if (year < 0) {
    year = 0;
  } else if (year > 127) {
    year = 127;
  }

  const u16 date = static_cast<u16>(((year & 0x7F) << 9) |
                                    ((value.tm_mon + 1) << 5) |
                                    (value.tm_mday & 0x1F));
  const u16 time = static_cast<u16>(((value.tm_hour & 0x1F) << 11) |
                                    ((value.tm_min & 0x3F) << 5) |
                                    ((value.tm_sec / 2) & 0x1F));
  return FatTimestamp{time, date};
}

FatTimestamp fat_time_encode_now() {
  // ローカル時刻を取得し、呼出し元の環境に依存するtmポインタを値へコピーする。
  const std::time_t now = std::time(nullptr);
  std::tm value{};
  const std::tm* local = std::localtime(&now);
  if (local != nullptr) {
    value = *local;
  }
  return fat_time_encode(value);
}

}  // namespace hudisk
