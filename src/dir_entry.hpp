#pragma once

#include <string>

#include "types.hpp"

namespace hudisk {

struct DirEntry {
  u32 offset = 0;
  std::string name;
  u8 attr = 0;
  u16 cluster = 0;
  u32 size = 0;

  bool directory() const { return (attr & 0x10) != 0; }
  bool volume() const { return (attr & 0x08) != 0; }
};

}  // namespace hudisk
