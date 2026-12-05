#!/usr/bin/env ruby

require "fileutils"

HERE = __dir__
OUT  = File.join(HERE, "smoke_input")

def pattern(size)
  Array.new(size) { |i| (i * 37 + 11) & 0xFF }.pack("C*")
end

files = {
  "README.TXT"             => "HUDISK SMOKE TEST!!.",
  "EMPTY.DAT"              => "",
  "ONE.BIN"                => pattern(1),
  "SEC1.BIN"               => pattern(1024),
  "SEC1P.BIN"              => pattern(1025),
  "MULTI.BIN"              => pattern(5000),
  "LongFileName18Char.TXT" => "LongNameTest0123456789ABCDEFGHIJ",
  "日本語.TXT"              => pattern(24),
  "MixedCase.txt"          => "MixedCase-16Byte",
  "SUB1/INSIDE.TXT"        => pattern(40),
  "SUB1/DEEP/DEEP.BIN"     => pattern(2048),
  "READONLY.TXT"           => pattern(12),
  "DELETED.TXT"            => pattern(16),
}

FileUtils.rm_rf(OUT)
files.each do |path, data|
  full = File.join(OUT, path)
  FileUtils.mkdir_p(File.dirname(full))
  File.binwrite(full, data)
  puts format("%-28s %5d bytes", path, data.bytesize)
end
