#pragma once

#include "layout.hpp"

namespace hudisk {

class DiskImage;

VolumeLayout pc98_hdd_volume(DiskImage& disk, u32 partition_number);

}  // namespace hudisk
