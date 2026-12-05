#!/usr/bin/env ruby

require "tmpdir"
require_relative "unit_helper"
require_relative "xdf_builder"
require_relative "../ruby/HuDiskImage"

HUD = HuDiskImage

Dir.mktmpdir("hudisk_unit_fs") do |tmp|
  path = File.join(tmp, "fixture.xdf")
  builder = XdfBuilder.new
  builder.add_root_file("A.TXT", "abc")
  builder.add_root_dir("SUB")
  builder.write(path)

  disk = HUD::DiskImage.new(path)
  fat = HUD::Fat12.new(disk)
  codec = HUD::NameCodec.new(false)
  directory = HUD::Directory.new(disk, fat, codec)
  fs = HUD::FileSystem.new(disk, fat, directory, codec)

  check("parse absolute path") { fs.parse_path("/SUB/./A.TXT") == ["SUB", "A.TXT"] }
  check("parse parent component") { fs.parse_path("A/../B") == ["B"] }
  check("parse clamps above root") { fs.parse_path("../../A") == ["A"] }
  check("parse rejects empty") do
    begin
      fs.parse_path("")
      false
    rescue HUD::Error
      true
    end
  end
  check("parse rejects drive letter") do
    begin
      fs.parse_path("A:foo")
      false
    rescue HUD::Error
      true
    end
  end
  check("display path") { fs.display_path("SUB/..") == "/" }

  check("list root sorted") { fs.list("/").map(&:name) == ["A.TXT".b, "SUB".b] }
  sub_entry = directory.find(0, "SUB")
  check("resolve directory") { fs.resolve_dir("SUB") == sub_entry.cluster }
  _parent, file_entry = fs.resolve_entry("A.TXT")
  check("read file") { fs.read(file_entry) == "abc".b }
  check("lookup missing returns nil") { fs.lookup_entry("NOPE.TXT").nil? }
  check("resolve missing raises") do
    begin
      fs.resolve_entry("NOPE.TXT")
      false
    rescue HUD::Error
      true
    end
  end
end

finish
