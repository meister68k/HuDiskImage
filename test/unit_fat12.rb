#!/usr/bin/env ruby

require "tmpdir"
require_relative "unit_helper"
require_relative "xdf_builder"
require_relative "../ruby/HuDiskImage"

HUD = HuDiskImage

Dir.mktmpdir("hudisk_unit_fat") do |tmp|
  path = File.join(tmp, "blank.xdf")
  XdfBuilder.new.write(path)

  disk = HUD::DiskImage.new(path)
  fat = HUD::Fat12.new(disk)

  check("reserved entry 0") { fat.read(0) == 0xFFF }
  check("free cluster 2") { fat.read(2).zero? }
  check("chain_end? 0xFF8") { fat.chain_end?(0xFF8) }
  check("chain_end? 0xFFF") { fat.chain_end?(0xFFF) }
  check("chain_end? 0xFF6 is not end") { !fat.chain_end?(0xFF6) }

  clusters = fat.alloc(3)
  check("alloc returns first free clusters") { clusters == [2, 3, 4] }
  check("alloc links chain") { fat.chain(2) == [2, 3, 4] }
  check("alloc sets end") { fat.read(4) == 0xFFF }
  check("last cluster") { fat.last(2) == 4 }
  check("chain with limit") { fat.chain(2, 2) == [2, 3] }
  begin
    fat.chain(2, 5)
    check("short chain raises") { false }
  rescue HUD::Error
    check("short chain raises") { true }
  end

  second = File.join(tmp, "blank2.xdf")
  XdfBuilder.new.write(second)
  disk2 = HUD::DiskImage.new(second)
  fat2 = HUD::Fat12.new(disk2)
  fat2.write(2, 0x123)
  fat2.write(3, 0x456)
  fat2.write(4, 0x789)
  fat2.write(3, 0xABC)
  check("even neighbor preserved") { fat2.read(2) == 0x123 }
  check("odd value written") { fat2.read(3) == 0xABC }
  check("next neighbor preserved") { fat2.read(4) == 0x789 }

  fat.free_chain(2)
  check("free_chain clears chain") { clusters.all? { |c| fat.read(c).zero? } }

  fat1_offset = HUD::Layout::FAT1_START * HUD::Layout::SECTOR_SIZE
  fat2_offset = HUD::Layout::FAT2_START * HUD::Layout::SECTOR_SIZE
  fat_size = HUD::Layout::FAT_SECTORS * HUD::Layout::SECTOR_SIZE
  disk3 = HUD::DiskImage.new(second)
  fat3 = HUD::Fat12.new(disk3)
  disk3.set_byte(fat2_offset, 0x00)
  check("fat copies differ before sync") do
    disk3.bytes(fat1_offset, fat_size) != disk3.bytes(fat2_offset, fat_size)
  end
  fat3.sync
  check("sync makes copies equal") do
    disk3.bytes(fat1_offset, fat_size) == disk3.bytes(fat2_offset, fat_size)
  end
end

finish
