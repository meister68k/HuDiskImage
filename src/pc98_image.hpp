//
// HuDiskImage - pc98_image.hpp
//
// T98-Next NHDヘッダー、PC-98パーティション表、FAT16 BPBを解析する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include "layout.hpp"

namespace hudisk {

class DiskImage;

// NHDヘッダーを検査し、データ領域の開始バイト位置を返す。
u32 pc98_data_offset(const DiskImage& disk);

// NHD内の指定PC-98パーティションを検査し、FAT16領域の配置を返す。
VolumeLayout pc98_hdd_volume(DiskImage& disk, u32 partition_number);

}  // namespace hudisk
