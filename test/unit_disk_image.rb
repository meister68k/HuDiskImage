#!/usr/bin/env ruby

require "tmpdir"
require_relative "unit_helper"
require_relative "xdf_builder"
require_relative "../ruby/HuDiskImage"

HUD = HuDiskImage

Dir.mktmpdir("hudisk_unit_disk") do |tmp|
  path = File.join(tmp, "blank.xdf")
  XdfBuilder.new.write(path)

  disk = HUD::DiskImage.new(path)
  check("loads image") { disk.bytes(0, 4) == "\x00".b * 4 }
  check("not dirty initially") { !disk.dirty? }
  check("byte read") { disk.byte(0).zero? }

  disk.set_byte(0, 0xAB)
  check("set_byte marks dirty") { disk.dirty? }
  check("set_byte value") { disk.byte(0) == 0xAB }

  begin
    disk.transaction do
      disk.set_byte(1, 0xCD)
      raise "rollback"
    end
  rescue RuntimeError
  end
  check("rollback restores bytes") { disk.byte(1).zero? }
  check("rollback keeps prior change") { disk.byte(0) == 0xAB }
  check("rollback keeps dirty state") { disk.dirty? }

  disk.transaction { disk.set_byte(2, 0xEF) }
  check("commit applies change") { disk.byte(2) == 0xEF }
  disk.save
  check("save clears dirty") { !disk.dirty? }

  reloaded = HUD::DiskImage.new(path)
  check("saved bytes persist") { reloaded.byte(0) == 0xAB && reloaded.byte(2) == 0xEF }

  disk.copy(0, 10, 2)
  check("copy copies region") { disk.bytes(10, 2) == "\xAB\x00".b }

  short = File.join(tmp, "short.xdf")
  File.binwrite(short, "x")
  begin
    HUD::DiskImage.new(short)
    check("short image rejected") { false }
  rescue HUD::Error => e
    check("short image rejected") { e.message.include?("invalid image size") }
  end

  begin
    HUD::DiskImage.new(File.join(tmp, "missing.xdf"))
    check("missing image rejected") { false }
  rescue HUD::Error
    check("missing image rejected") { true }
  end
end

finish
