#!/usr/bin/env ruby

require "open3"
require "tmpdir"
require "digest"
require_relative "xdf_builder"

ROOT = File.expand_path("..", __dir__)
TOOL = ENV["HUDISK_BIN"] || File.join(ROOT, "build", "host", "HuDiskImage")
SECTOR = XdfBuilder::SECTOR_SIZE

unless File.file?(TOOL)
  abort "FAIL: tool not found: #{TOOL} (run make host or set HUDISK_BIN)"
end

$checks = 0
$failures = 0

def check(desc)
  $checks += 1
  if yield
    print "."
  else
    $failures += 1
    puts "\nFAIL: #{desc}"
  end
rescue => e
  $failures += 1
  puts "\nERROR: #{desc}: #{e.class}: #{e.message}"
end

def run_raw(*args)
  Open3.capture3(TOOL, *args)
end

def run(image, *args)
  run_raw(image, *args)
end

def run_msdos(image, *args)
  run_raw("--msdos", image, *args)
end

def sdata(size, seed = 0)
  Array.new(size) { |i| (i * 37 + 11 + seed) & 0xFF }.pack("C*")
end

def blank(tmp)
  path = File.join(tmp, "blank_#{rand(1 << 30)}.xdf")
  XdfBuilder.new.write(path)
  path
end

Dir.mktmpdir("hudisk_generated") do |tmp|
  img = blank(tmp)
  out, _err, st = run(img, "ls")
  check("blank ls exits 0") { st.exitstatus == 0 }
  check("blank ls has header") { out == "Directory of /\n\n" }

  sizes = { "S0.BIN" => 0, "S1.BIN" => 1, "S1024.BIN" => 1024,
            "S1025.BIN" => 1025, "S3000.BIN" => 3000 }
  expected = {}
  sizes.each do |name, size|
    data = sdata(size, size)
    expected[name] = data
    host = File.join(tmp, name)
    File.binwrite(host, data)
    _o, _e, put_status = run(img, "put", host)
    check("put #{name}") { put_status.exitstatus == 0 }
  end

  built = XdfBuilder.load(img)
  sizes.each do |name, size|
    entry = built.find_root(name)
    check("entry exists: #{name}") { !entry.nil? }
    next unless entry
    check("size field: #{name}") { entry[:size] == size }
    chain = built.cluster_chain(entry[:cluster])
    expected_count = (size + SECTOR - 1) / SECTOR
    check("cluster count: #{name}") { chain.size == expected_count }
    dest = File.join(tmp, "got_#{name}")
    _o, _e, get_status = run(img, "get", name, dest)
    check("get status: #{name}") { get_status.exitstatus == 0 }
    check("get content: #{name}") do
      get_status.exitstatus == 0 && File.binread(dest) == expected[name]
    end
  end
  check("FAT1 == FAT2 after writes") do
    built.data[1 * SECTOR, 2 * SECTOR] == built.data[3 * SECTOR, 2 * SECTOR]
  end

  img = blank(tmp)
  zero_host = File.join(tmp, "ZERO.DAT")
  File.binwrite(zero_host, "")
  run(img, "put", zero_host)
  built = XdfBuilder.load(img)
  zero_entry = built.find_root("ZERO.DAT")
  check("zero-byte size") { zero_entry && zero_entry[:size] == 0 }
  check("zero-byte has no cluster") { zero_entry && zero_entry[:cluster] == 0 }
  check("zero-byte did not allocate cluster 2") { built.fat(2) == 0 }

  img = blank(tmp)
  pattern = sdata(1024, 7)
  seed = XdfBuilder.new
  seed.boot_pattern(pattern)
  seed.write(img)
  boot_host = File.join(tmp, "BOOT.BIN")
  File.binwrite(boot_host, sdata(500, 14))
  run(img, "put", boot_host)
  built = XdfBuilder.load(img)
  check("IPL area preserved") { built.boot_bytes(1024) == pattern }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.boot_pattern(sdata(2048, 22))
  seed.write(img)
  tail = XdfBuilder.load(img).data.byteslice(1024, 1024)
  ipl_data = sdata(1024, 23)
  ipl_host = File.join(tmp, "IPL.BIN")
  File.binwrite(ipl_host, ipl_data)
  _out, err, st = run(img, "mbr", ipl_host)
  check("mbr exits 0") { st.exitstatus == 0 && err.empty? }
  built = XdfBuilder.load(img)
  check("mbr writes XDF IPL") { built.boot_bytes(1024) == ipl_data }
  check("mbr leaves XDF bytes after IPL") do
    built.data.byteslice(1024, 1024) == tail
  end

  [1023, 1025].each do |size|
    img = blank(tmp)
    bad_host = File.join(tmp, "BAD#{size}.BIN")
    File.binwrite(bad_host, sdata(size, 24))
    before = Digest::SHA256.file(img).hexdigest
    _out, err, st = run(img, "mbr", bad_host)
    check("mbr rejects #{size}-byte IPL") { st.exitstatus == 1 }
    check("mbr reports IPL size #{size}") { err.include?("exactly 1024 bytes") }
    check("mbr size failure leaves image unchanged #{size}") do
      Digest::SHA256.file(img).hexdigest == before
    end
  end

  img = blank(tmp)
  _out, _err, st = run(img, "mbr", File.join(tmp, "missing-ipl.bin"))
  check("mbr missing IPL exits 1") { st.exitstatus == 1 }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.boot_pattern(sdata(4096, 25))
  seed.write(img)
  image_data = XdfBuilder.load(img).data
  before = Digest::SHA256.file(img).hexdigest
  out, err, st = run(img, "_b_read", "1")
  check("_b_read XDF sector exits 0") { st.exitstatus == 0 && err.empty? }
  check("_b_read XDF sector content") do
    out.b == image_data.byteslice(1024, 1024).b
  end
  out, _err, st = run(img, "_b_read", "0x1", "0x2")
  check("_b_read XDF hex length exits 0") { st.exitstatus == 0 }
  check("_b_read XDF multiple sectors") do
    out.b == image_data.byteslice(1024, 2048).b
  end
  out, _err, st = run(img, "_b_read", "0x0", "0")
  check("_b_read XDF zero length exits 0") do
    st.exitstatus == 0 && out.empty?
  end
  out, _err, st = run(img, "_b_read", "1232", "0")
  check("_b_read XDF zero length at end") do
    st.exitstatus == 0 && out.empty?
  end
  out, _err, st = run(img, "_b_read", "1232")
  check("_b_read XDF out of range exits 1") do
    st.exitstatus == 1 && out.empty?
  end
  out, _err, st = run(img, "_b_read", "1231", "2")
  check("_b_read XDF length past end exits 1") do
    st.exitstatus == 1 && out.empty?
  end
  _out, _err, st = run(img, "_b_read", "0x")
  check("_b_read invalid hex exits 2") { st.exitstatus == 2 }
  _out, _err, st = run(img, "_b_read", "-1")
  check("_b_read negative sector exits 2") { st.exitstatus == 2 }
  _out, _err, st = run(img, "_b_read")
  check("_b_read without sector exits 2") { st.exitstatus == 2 }
  _out, _err, st = run(img, "_b_read", "0", "1", "2")
  check("_b_read extra arguments exit 2") { st.exitstatus == 2 }
  check("_b_read leaves image unchanged") do
    Digest::SHA256.file(img).hexdigest == before
  end

  img = blank(tmp)
  lower = File.join(tmp, "readme.txt")
  File.binwrite(lower, sdata(10, 1))
  _o, _e, st = run_msdos(img, "put", lower)
  check("msdos put exits 0") { st.exitstatus == 0 }
  built = XdfBuilder.load(img)
  entry = built.find_root("README.TXT", msdos: true)
  check("msdos uppercase name") { entry && entry[:name] == "README.TXT".b }
  raw = built.root_raw(entry[:index])
  check("msdos name8") { raw.byteslice(0, 8) == "README  ".b }
  check("msdos ext3") { raw.byteslice(8, 3) == "TXT".b }
  check("msdos extarea zero") { raw.byteslice(12, 10) == "\x00".b * 10 }

  img = blank(tmp)
  jp_name = "英.TXT"
  jp_host = File.join(tmp, jp_name)
  jp_data = sdata(24, 19)
  File.binwrite(jp_host, jp_data)
  _o, _e, st = run_msdos(img, "put", jp_host)
  check("msdos cp932 put exits 0") { st.exitstatus == 0 }
  built = XdfBuilder.load(img)
  jp_entry = built.find_root(jp_name, msdos: true)
  check("msdos cp932 name preserved") do
    jp_entry && jp_entry[:name] == jp_name.encode("CP932").b
  end
  jp_raw = built.root_raw(jp_entry[:index])
  check("msdos cp932 trail byte not uppercased") do
    jp_raw.byteslice(0, 2) == "\x89\x70".b
  end
  jp_dest = File.join(tmp, "jp_got.bin")
  _o, _e, st = run_msdos(img, "get", jp_name, jp_dest)
  check("msdos cp932 get content") do
    st.exitstatus == 0 && File.binread(jp_dest) == jp_data
  end

  img = blank(tmp)
  mixed = File.join(tmp, "MixedCase.txt")
  File.binwrite(mixed, sdata(16, 2))
  run(img, "put", mixed)
  built = XdfBuilder.load(img)
  check("human preserves case") do
    entry = built.find_root("MixedCase.txt")
    entry && entry[:name] == "MixedCase.txt".b
  end

  img = blank(tmp)
  long_name = "LongFileName18Char.TXT"
  long_host = File.join(tmp, long_name)
  File.binwrite(long_host, sdata(32, 3))
  run(img, "put", long_host)
  built = XdfBuilder.load(img)
  entry = built.find_root(long_name)
  check("human long name decode") { entry && entry[:name] == long_name.b }
  raw = built.root_raw(entry[:index])
  check("human long name8") { raw.byteslice(0, 8) == "LongFile".b }
  check("human long extarea") { raw.byteslice(12, 10).start_with?("Name18Char".b) }

  img = blank(tmp)
  _o, _e, st = run(img, "mkdir", "DIR1")
  check("mkdir exits 0") { st.exitstatus == 0 }
  built = XdfBuilder.load(img)
  dir_entry = built.find_root("DIR1")
  check("mkdir entry is dir") { dir_entry && dir_entry[:is_dir] }
  dir_cluster = dir_entry && dir_entry[:cluster]
  check("mkdir has one cluster") { built.cluster_chain(dir_cluster).size == 1 }
  dot = built.decode_raw(built.data.byteslice(built.cluster_offset(dir_cluster), 32))
  dotdot = built.decode_raw(built.data.byteslice(built.cluster_offset(dir_cluster) + 32, 32))
  check("mkdir dot entry") { dot[:name] == ".".b && dot[:is_dir] }
  check("mkdir dotdot entry") { dotdot[:name] == "..".b && dotdot[:is_dir] }

  _o, _e, st = run(img, "rmdir", "DIR1")
  check("rmdir empty exits 0") { st.exitstatus == 0 }
  built = XdfBuilder.load(img)
  check("rmdir marks entry deleted") do
    built.root_raw(dir_entry[:index]).getbyte(0) == 0xE5
  end
  check("rmdir frees cluster") { built.fat(dir_cluster) == 0 }

  img = blank(tmp)
  run(img, "mkdir", "DIR2")
  inside = File.join(tmp, "INSIDE.BIN")
  File.binwrite(inside, sdata(100, 4))
  run(img, "put", inside, "DIR2/")
  _o, err, st = run(img, "rmdir", "DIR2")
  check("rmdir non-empty exits 1") { st.exitstatus == 1 }
  check("rmdir non-empty message") { err.include?("directory not empty") }
  _o, err, st = run(img, "rm", "DIR2")
  check("rm directory exits 1") { st.exitstatus == 1 }
  check("rm directory message") { err.include?("is a directory") }

  img = blank(tmp)
  run(img, "mkdir", "BIG")
  big_host = File.join(tmp, "entry.bin")
  File.binwrite(big_host, sdata(1, 18))
  built_before = XdfBuilder.load(img)
  big_dir = built_before.find_root("BIG")
  31.times do |i|
    run(img, "put", big_host, format("BIG/E%02d.BIN", i))
  end
  built = XdfBuilder.load(img)
  check("subdirectory extends to second cluster") do
    built.cluster_chain(big_dir[:cluster]).size == 2
  end
  out, _err, st = run(img, "ls", "BIG")
  check("extended directory lists last entry") do
    st.exitstatus == 0 && out.include?("E30.BIN")
  end

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_root_file("DEL.BIN", sdata(3000, 5))
  seed.write(img)
  before = XdfBuilder.load(img)
  del_entry = before.find_root("DEL.BIN")
  del_chain = before.cluster_chain(del_entry[:cluster])
  check("rm fixture chain length") { del_chain.size == 3 }
  _o, _e, st = run(img, "rm", "DEL.BIN")
  check("rm exits 0") { st.exitstatus == 0 }
  after = XdfBuilder.load(img)
  check("rm marks entry deleted") { after.root_raw(del_entry[:index]).getbyte(0) == 0xE5 }
  check("rm frees all clusters") { del_chain.all? { |c| after.fat(c) == 0 } }
  check("rm keeps FAT copies equal") do
    after.data[1 * SECTOR, 2 * SECTOR] == after.data[3 * SECTOR, 2 * SECTOR]
  end

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_root_file("OVR.BIN", sdata(1024, 6))
  seed.write(img)
  old = XdfBuilder.load(img)
  old_entry = old.find_root("OVR.BIN")
  old_cluster = old_entry[:cluster]
  new_data = sdata(3000, 8)
  new_host = File.join(tmp, "new.bin")
  File.binwrite(new_host, new_data)
  _o, _e, st = run(img, "put", new_host, "OVR.BIN")
  check("overwrite exits 0") { st.exitstatus == 0 }
  built = XdfBuilder.load(img)
  entry = built.find_root("OVR.BIN")
  check("overwrite size") { entry && entry[:size] == 3000 }
  check("overwrite new chain") { entry && built.cluster_chain(entry[:cluster]).size == 3 }
  check("overwrite frees old cluster") { built.fat(old_cluster) == 0 }
  dest = File.join(tmp, "ovr_got.bin")
  run(img, "get", "OVR.BIN", dest)
  check("overwrite content") { File.binread(dest) == new_data }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_root_file("A.BIN", sdata(2048, 9))
  seed.add_root_file("B.BIN", sdata(2048, 10))
  seed.write(img)
  frag = XdfBuilder.load(img)
  a_entry = frag.find_root("A.BIN")
  b_entry = frag.find_root("B.BIN")
  frag.free_clusters(a_entry[:cluster], b_entry[:cluster])
  frag.write(img)
  c_data = sdata(2048, 11)
  c_host = File.join(tmp, "C.BIN")
  File.binwrite(c_host, c_data)
  _o, _e, st = run(img, "put", c_host)
  check("fragmented put exits 0") { st.exitstatus == 0 }
  built = XdfBuilder.load(img)
  c_entry = built.find_root("C.BIN")
  check("fragmented chain is non-contiguous") do
    c_entry && built.cluster_chain(c_entry[:cluster]) == [a_entry[:cluster], b_entry[:cluster]]
  end
  c_dest = File.join(tmp, "c_got.bin")
  run(img, "get", "C.BIN", c_dest)
  check("fragmented content") { File.binread(c_dest) == c_data }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_root_file("A.TXT", sdata(50, 12))
  seed.write(img)
  out, _err, st = run(img, "cat", "A.TXT", "MISSING.TXT")
  check("cat failure exits 1") { st.exitstatus == 1 }
  check("cat failure emits nothing") { out.b.empty? }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_volume_label("MYDISK")
  seed.write(img)
  out, _err, st = run(img, "ls")
  check("volume label ls exits 0") { st.exitstatus == 0 }
  check("volume label display") { st.exitstatus == 0 && out.include?("<VOL>") && out.include?("MYDISK") }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_root_file("GONE.TXT", sdata(10, 13), deleted: true)
  seed.write(img)
  out, _err, st = run(img, "ls")
  check("deleted entry hidden") { st.exitstatus == 0 && !out.include?("GONE.TXT") }

  img = blank(tmp)
  seed = XdfBuilder.new
  seed.add_root_file("LongFileNameA.TXT", sdata(10, 15))
  seed.add_root_file("LongFileNameB.TXT", sdata(10, 16))
  seed.write(img)
  _o, err, st = run_msdos(img, "get", "LongFile.TXT", File.join(tmp, "amb.bin"))
  check("msdos ambiguous lookup exits 1") { st.exitstatus == 1 }
  check("msdos ambiguous message") { err.include?("ambiguous filename") }

  img = blank(tmp)
  seed = XdfBuilder.new
  192.times { |i| seed.add_root_file(format("F%03d.TXT", i), "") }
  seed.write(img)
  _o, err, st = run(img, "mkdir", "FULL")
  check("root full mkdir exits 1") { st.exitstatus == 1 }
  check("root full message") { err.include?("no space") }

  img = blank(tmp)
  huge = File.join(tmp, "HUGE.BIN")
  File.binwrite(huge, sdata(1221 * SECTOR + 1, 17))
  before = Digest::SHA256.file(img).hexdigest
  _o, err, st = run(img, "put", huge)
  check("no space put exits 1") { st.exitstatus == 1 }
  check("no space message") { err.include?("no space on image") }
  check("failed put leaves image unchanged") do
    Digest::SHA256.file(img).hexdigest == before
  end

  img = blank(tmp)
  run(img, "mkdir", "GETDIR")
  _o, err, st = run(img, "get", "GETDIR", File.join(tmp, "never.bin"))
  check("get directory exits 1") { st.exitstatus == 1 }
  check("get directory message") { err.include?("is a directory") }

  img = blank(tmp)
  out, err, st = run_raw
  check("no arguments exits 0") { st.exitstatus == 0 }
  check("no arguments shows help") { out.include?("HuDiskImage") && err.empty? }
  _o, _e, st = run_raw(img, "bogus")
  check("unknown command exit 2") { st.exitstatus == 2 }
  _o, _e, st = run_raw(img, "mbr")
  check("mbr without IPL exit 2") { st.exitstatus == 2 }
  _o, _e, st = run_raw(img, "mbr", "a", "b")
  check("mbr with extra arguments exit 2") { st.exitstatus == 2 }
  _o, _e, st = run(img, "ls", "NOPE")
  check("missing path exit 1") { st.exitstatus == 1 }
  _o, _e, st = run(img, "put", File.join(tmp, "no-such-file"))
  check("missing host file exit 1") { st.exitstatus == 1 }
  run(img, "mkdir", "DUP")
  _o, err, st = run(img, "mkdir", "DUP")
  check("mkdir duplicate exit 1") { st.exitstatus == 1 && err.include?("file exists") }
  _o, _e, st = run(img, "ls", "DUP")
  check("ls on directory exit 0") { st.exitstatus == 0 }

  img = blank(tmp)
  long8 = File.join(tmp, "TOOLONGNAME.TXT")
  File.binwrite(long8, "x")
  _o, err, st = run_msdos(img, "put", long8)
  check("msdos too long exit 1") { st.exitstatus == 1 && err.include?("filename too long") }
  long18 = File.join(tmp, "ABCDEFGHIJKLMNOPQRS.TXT")
  File.binwrite(long18, "x")
  _o, err, st = run(img, "put", long18)
  check("human too long exit 1") { st.exitstatus == 1 && err.include?("filename too long") }

  img = blank(tmp)
  run(img, "mkdir", "KEEP")
  before = Digest::SHA256.file(img).hexdigest
  run(img, "ls")
  run(img, "ls", "KEEP")
  check("read-only commands do not modify image") do
    Digest::SHA256.file(img).hexdigest == before
  end
end

puts
puts "#{$checks} checks, #{$failures} failures"
exit($failures.zero? ? 0 : 1)
