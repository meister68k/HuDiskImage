#!/usr/bin/env ruby

require "open3"
require "fileutils"
require "tmpdir"
require "rbconfig"
require "digest"

ROOT     = File.expand_path("..", __dir__)
EXTERNAL_TOOL = ENV["HUDISK_BIN"]
TOOL     = EXTERNAL_TOOL || File.join(ROOT, "ruby", "HuDiskImage.rb")
FIXTURES = File.join(__dir__, "fixtures")
INPUT    = File.join(FIXTURES, "smoke_input")
MANIFEST = File.join(FIXTURES, "smoke_manifest.txt")

IMAGE_SIZE = 1_261_568

$checks = 0
$failures = 0

def check(desc)
  $checks += 1
  result = yield
  if result
    print "."
  else
    $failures += 1
    puts "\nFAIL: #{desc}"
  end
rescue => e
  $failures += 1
  puts "\nERROR: #{desc}: #{e.class}: #{e.message}"
end

def cp932(str)
  str.encode("CP932").b
end

def run_tool(image, *args)
  if EXTERNAL_TOOL
    Open3.capture3(TOOL, image, *args)
  else
    Open3.capture3(RbConfig.ruby, TOOL, image, *args)
  end
end

def run_tool_msdos(image, *args)
  if EXTERNAL_TOOL
    Open3.capture3(TOOL, "--msdos", image, *args)
  else
    Open3.capture3(RbConfig.ruby, TOOL, "--msdos", image, *args)
  end
end

def parse_entries(text)
  list = []
  text.b.split(/\r?\n/n).each do |line|
    next if line.strip.empty?
    list << line
  end
  list
end

def find_line(lines, name)
  needle = cp932(name)
  lines.find { |line| line.include?(needle) }
end

def entry_size(line)
  return :dir if line.include?("<DIR>".b)
  m = line.match(/(\d+)/n)
  m && m[1].to_i
end

def load_manifest(path)
  entries = []
  File.readlines(path, chomp: true).each do |line|
    next if line.empty? || line.start_with?("#")
    name, size, flag = line.split("\t")
    entries << { name: name, size: size.to_i, flag: flag }
  end
  entries
end

image = ENV["HUDISK_SMOKE_XDF"]
if image.nil? || image.empty?
  puts "SKIP: HUDISK_SMOKE_XDF is not set"
  exit 0
end
unless File.file?(image)
  puts "SKIP: image not found: #{image}"
  exit 0
end
unless File.file?(TOOL)
  abort "FAIL: tool not found: #{TOOL}"
end
unless File.size(image) == IMAGE_SIZE
  abort "FAIL: image size #{File.size(image)} (expected #{IMAGE_SIZE})"
end

entries = load_manifest(MANIFEST)
digest_before = Digest::SHA256.file(image).hexdigest

out, err, st = run_tool(image, "ls")
check("ls exits 0") { st.exitstatus == 0 }
root_lines = parse_entries(out)

root_entries = entries.reject { |e| e[:name].include?("/") }
root_entries.each do |entry|
  name = entry[:name]
  if entry[:flag] == "optional_deleted"
    check("deleted entry not listed: #{name}") { find_line(root_lines, name).nil? }
    next
  end

  line = find_line(root_lines, name)
  if entry[:flag].start_with?("optional")
    check("optional present or absent: #{name}") { true }
    next unless line
  else
    check("listed: #{name}") { !line.nil? }
    next unless line
  end
  check("size: #{name} = #{entry[:size]}") { entry_size(line) == entry[:size] }
end

check("SUB1 listed as directory") do
  line = find_line(root_lines, "SUB1")
  line && entry_size(line) == :dir
end
check("SUB1/DEEP listed as directory") do
  out2, _err2, st2 = run_tool(image, "ls", "SUB1")
  st2.exitstatus == 0 && find_line(parse_entries(out2), "DEEP")
end

Dir.mktmpdir("hudisk_smoke") do |tmp|
  entries.each do |entry|
    name = entry[:name]
    next if entry[:flag] == "optional_deleted"
    src = File.join(INPUT, name)
    next unless File.file?(src)

    dest = File.join(tmp, "get_#{File.basename(name)}")
    _o, _e, gst = run_tool(image, "get", name, dest)
    if entry[:flag].start_with?("optional")
      check("optional get (if present): #{name}") do
        if gst.exitstatus == 0
          File.binread(dest) == File.binread(src)
        else
          true
        end
      end
    else
      check("get succeeds: #{name}") { gst.exitstatus == 0 }
      check("get content: #{name}") do
        gst.exitstatus == 0 && File.binread(dest) == File.binread(src)
      end
    end
  end

  cat_names = ["README.TXT", "ONE.BIN", "SEC1.BIN"]
  cat_out, _e, cst = run_tool(image, "cat", *cat_names)
  check("cat exits 0") { cst.exitstatus == 0 }
  check("cat concatenation") do
    expected = cat_names.map { |n| File.binread(File.join(INPUT, n)) }.join.b
    cst.exitstatus == 0 && cat_out.b == expected
  end

  _o, _e, mst = run_tool_msdos(image, "ls")
  check("--msdos ls exits 0") { mst.exitstatus == 0 }
  check("--msdos ls shows README.TXT") do
    mst.exitstatus == 0 && !find_line(parse_entries(_o), "README.TXT").nil?
  end

  copy = File.join(tmp, "work.xdf")
  FileUtils.cp(image, copy)

  newfile = File.join(tmp, "NEWFILE.BIN")
  data1 = Array.new(3000) { |i| (i * 13 + 7) & 0xFF }.pack("C*")
  File.binwrite(newfile, data1)

  _o, _e, pst = run_tool(copy, "put", newfile)
  check("put NEWFILE.BIN") { pst.exitstatus == 0 }
  dest = File.join(tmp, "got_new.bin")
  _o, _e, gst = run_tool(copy, "get", "NEWFILE.BIN", dest)
  check("get NEWFILE.BIN") { gst.exitstatus == 0 }
  check("NEWFILE.BIN content") { gst.exitstatus == 0 && File.binread(dest) == data1.b }

  data2 = Array.new(1500) { |i| (i * 5 + 3) & 0xFF }.pack("C*")
  File.binwrite(newfile, data2)
  _o, _e, ost = run_tool(copy, "put", newfile)
  check("overwrite NEWFILE.BIN") { ost.exitstatus == 0 }
  dest2 = File.join(tmp, "got_new2.bin")
  _o, _e, gst2 = run_tool(copy, "get", "NEWFILE.BIN", dest2)
  check("overwritten content") { gst2.exitstatus == 0 && File.binread(dest2) == data2.b }

  _o, _e, dirst = run_tool(copy, "mkdir", "NEWDIR")
  check("mkdir NEWDIR") { dirst.exitstatus == 0 }
  inside = File.join(tmp, "INSIDE.BIN")
  File.binwrite(inside, data1)
  _o, _e, pst2 = run_tool(copy, "put", inside, "NEWDIR/")
  check("put into NEWDIR/") { pst2.exitstatus == 0 }
  dest3 = File.join(tmp, "got_inside.bin")
  _o, _e, gst3 = run_tool(copy, "get", "NEWDIR/INSIDE.BIN", dest3)
  check("get NEWDIR/INSIDE.BIN") { gst3.exitstatus == 0 }
  check("NEWDIR/INSIDE.BIN content") { gst3.exitstatus == 0 && File.binread(dest3) == data1.b }

  _o, _e, rst = run_tool(copy, "rm", "NEWDIR/INSIDE.BIN")
  check("rm NEWDIR/INSIDE.BIN") { rst.exitstatus == 0 }
  _o, _e, rdst = run_tool(copy, "rmdir", "NEWDIR")
  check("rmdir NEWDIR") { rdst.exitstatus == 0 }

  check("FAT copies equal after writes") do
    data = File.binread(copy)
    data[1024, 2048] == data[3072, 2048]
  end
end

digest_after = Digest::SHA256.file(image).hexdigest
check("source image unchanged by read-only commands") { digest_before == digest_after }

puts
puts "#{$checks} checks, #{$failures} failures"
exit($failures.zero? ? 0 : 1)
