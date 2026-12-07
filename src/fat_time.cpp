#include "fat_time.hpp"

#include <ctime>

namespace hudisk {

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
  const std::time_t now = std::time(nullptr);
  std::tm value{};
  const std::tm* local = std::localtime(&now);
  if (local != nullptr) {
    value = *local;
  }
  return fat_time_encode(value);
}

}  // namespace hudisk
