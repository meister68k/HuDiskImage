//
// HuDiskImage - hdd_image.hpp
//
// SASI rawイメージのHuman68kパーティション表とFAT16 BPBを解析する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <span>

#include "layout.hpp"

namespace hudisk {

class DiskImage;

// SASI rawイメージのHuman68kパーティションを検査し、ボリューム配置を返す。
VolumeLayout hdd_volume(DiskImage& disk, u32 partition_number);

// 選択されたHuman68kパーティションを空のFAT16ボリュームとして初期化する。
void format_human68k_partition(DiskImage& disk, u32 partition_number);

// 選択されたパーティションの先頭へ1024バイトのIPLを書き込む。
void write_partition_ipl(DiskImage& disk, u32 partition_number,
                         std::span<const u8> ipl, bool write_bpb);

}  // namespace hudisk
