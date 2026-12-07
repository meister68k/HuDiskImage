#pragma once

#include "types.hpp"

namespace hudisk::layout {

inline constexpr u32 SECTOR_SIZE  = 1024;
inline constexpr u32 SECTOR_COUNT = 1232;
inline constexpr u32 IMAGE_SIZE   = 1'261'568;

inline constexpr u32 FAT1_START   = 1;
inline constexpr u32 FAT2_START   = 3;
inline constexpr u32 FAT_SECTORS  = 2;
inline constexpr u32 ROOT_START   = 5;
inline constexpr u32 ROOT_SECTORS = 6;
inline constexpr u32 ROOT_ENTRIES = 192;
inline constexpr u32 DATA_START   = 11;
inline constexpr u32 ENTRY_SIZE   = 32;

inline constexpr u16 FIRST_CLUSTER = 2;
inline constexpr u16 MAX_CLUSTER   = 1222;
inline constexpr u16 FAT_END_MIN   = 0xFF8;
inline constexpr u16 FAT_CHAIN_MAX = 0xFF6;
inline constexpr u16 FAT_END       = 0xFFF;

}  // namespace hudisk::layout
