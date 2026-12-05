#!/usr/bin/env ruby

require_relative "unit_helper"
require_relative "../ruby/HuDiskImage"

HUD = HuDiskImage

human = HUD::NameCodec.new(false)
msdos = HUD::NameCodec.new(true)

struct = human.encode("LongFileName18Char.TXT")
check("human name8") { struct[:name8] == "LongFile".b }
check("human ext3") { struct[:ext3] == "TXT".b }
check("human extarea") { struct[:extarea].start_with?("Name18Char".b) }

raw = human.build_entry(struct, 0x20, 5, 32)
info = human.decode(raw)
check("human decode name") { info[:name] == "LongFileName18Char.TXT".encode("CP932").b }
check("decode cluster and size") { info[:cluster] == 5 && info[:size] == 32 }

mstruct = msdos.encode("readme.txt")
check("msdos uppercases") { mstruct[:name8] == "README  ".b && mstruct[:ext3] == "TXT".b }
check("msdos extarea zero") { mstruct[:extarea] == "\x00".b * 10 }

jp = msdos.encode("英.TXT")
check("cp932 trail byte preserved") { jp[:name8].byteslice(0, 2) == "\x89\x70".b }
check("cp932 case-insensitive match") do
  msdos.match?(msdos.to_cp932("英.TXT"), msdos.to_cp932("英.txt"))
end

dot_raw = human.build_entry(human.dot_struct("."), 0x10, 7, 0)
check("dot struct") { human.decode(dot_raw)[:name] == ".".b }

leading = { name8: "\xE5ABC    ".b, ext3: "   ".b, extarea: "\x00".b * 10 }
leading_raw = human.build_entry(leading, 0x20, 0, 0)
check("leading 0xE5 encoded as 0x05") { leading_raw.getbyte(0) == 0x05 }
check("leading 0xE5 decoded") { human.decode(leading_raw)[:name].getbyte(0) == 0xE5 }

begin
  human.encode("ABCDEFGHIJKLMNOPQRS.TXT")
  check("human long body rejected") { false }
rescue HUD::Error => e
  check("human long body rejected") { e.message.include?("filename too long") }
end

begin
  msdos.encode("TOOLONGNAME.TXT")
  check("msdos long body rejected") { false }
rescue HUD::Error => e
  check("msdos long body rejected") { e.message.include?("filename too long") }
end

["a b.txt", "bad*.txt", "bad?.txt", ".hidden"].each do |name|
  begin
    human.encode(name)
    check("invalid name rejected: #{name}") { false }
  rescue HUD::Error
    check("invalid name rejected: #{name}") { true }
  end
end

[".", ".."].each do |name|
  begin
    human.encode(name)
    check("dot name rejected: #{name}") { false }
  rescue HUD::Error
    check("dot name rejected: #{name}") { true }
  end
end

check("human name matching is case-insensitive") do
  human.match?(human.to_cp932("Readme.TXT"), human.to_cp932("README.txt"))
end

finish
