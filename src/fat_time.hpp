#pragma once

#include <ctime>

#include "types.hpp"

namespace hudisk {

struct FatTimestamp {
  u16 time;
  u16 date;
};

FatTimestamp fat_time_encode(const std::tm& value);
FatTimestamp fat_time_encode_now();

}  // namespace hudisk
