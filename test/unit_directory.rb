#!/usr/bin/env ruby

require "tmpdir"
require_relative "unit_helper"
require_relative "xdf_builder"
require_relative "../ruby/HuDiskImage"

HUD = HuDiskImage

Dir.mktmpdir("hudisk_unit_dir") do |tmp|
  path = File.join(tmp, "blank.xdf")
  XdfBuilder.new.write(path)

  disk = HUD::DiskImage.new(path)
  fat = HUD::Fat12.new(disk)
  human = HUD::NameCodec.new(false)
  directory = HUD::Directory.new(disk, fat, human)

  struct = human.encode("A.TXT")
  cluster = fat.alloc(1).first
  disk.write_bytes(directory.cluster_offset(cluster), "\x00".b * HUD::Layout::SECTOR_SIZE)
  directory.add(0, struct, 0x20, cluster, 3)

  entry = directory.find(0, "a.txt")
  check("find is case-insensitive") { entry && entry.name == "A.TXT".b }
  check("entry cluster and size") { entry.cluster == cluster && entry.size == 3 }
  check("entries list") { directory.entries(0).map(&:name) == ["A.TXT".b] }

  directory.update(entry.offset, cluster, 99)
  entry = directory.find(0, "A.TXT")
  check("update size") { entry.size == 99 }

  directory.delete(entry.offset)
  check("deleted not found") { directory.find(0, "A.TXT").nil? }
  check("deleted not listed") { directory.entries(0).empty? }

  msdos = HUD::NameCodec.new(true)
  msdos_directory = HUD::Directory.new(disk, fat, msdos)
  struct_a = human.encode("LongFileNameA.TXT")
  struct_b = human.encode("LongFileNameB.TXT")
  cluster_a = fat.alloc(1).first
  cluster_b = fat.alloc(1).first
  directory.add(0, struct_a, 0x20, cluster_a, 0)
  directory.add(0, struct_b, 0x20, cluster_b, 0)
  begin
    msdos_directory.find(0, "LongFile.TXT")
    check("ambiguous name raises") { false }
  rescue HUD::Error => e
    check("ambiguous name raises") { e.message.include?("ambiguous") }
  end

  second = File.join(tmp, "blank2.xdf")
  XdfBuilder.new.write(second)
  disk2 = HUD::DiskImage.new(second)
  fat2 = HUD::Fat12.new(disk2)
  directory2 = HUD::Directory.new(disk2, fat2, human)

  dir_cluster = fat2.alloc(1).first
  base = directory2.cluster_offset(dir_cluster)
  disk2.write_bytes(base, "\x00".b * HUD::Layout::SECTOR_SIZE)
  disk2.write_bytes(base, human.build_entry(human.dot_struct("."), 0x10, dir_cluster, 0))
  disk2.write_bytes(base + HUD::Layout::ENTRY_SIZE,
                    human.build_entry(human.dot_struct(".."), 0x10, 0, 0))
  check("empty directory") { directory2.empty?(dir_cluster) }

  33.times do |index|
    child = human.encode(format("E%02d.BIN", index))
    directory2.add(dir_cluster, child, 0x20, 0, 0)
  end
  check("directory extends cluster") { fat2.chain(dir_cluster).size == 2 }
  check("directory no longer empty") { !directory2.empty?(dir_cluster) }
  check("extended directory finds last entry") do
    !directory2.find(dir_cluster, "E32.BIN").nil?
  end
end

finish
