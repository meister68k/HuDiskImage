#!/usr/bin/env ruby

require "open3"
require "tmpdir"
require "digest"
require_relative "xdf_builder"

ROOT = File.expand_path("..", __dir__)
TOOL = ENV["HUDISK_BIN"] || File.join(ROOT, "build", "host", "HuDiskImage")

unless File.file?(TOOL)
  abort "FAIL: tool not found: #{TOOL} (run make host or set HUDISK_BIN)"
end

SASI_RECORD = 256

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

def run_image(image, *args)
  run_raw(image, *args)
end

def run_partition(image, number, *args)
  run_raw("--partition", number.to_s, image, *args)
end

def sdata(size, seed = 0)
  Array.new(size) { |i| (i * 37 + 11 + seed) & 0xFF }.pack("C*")
end

def be16(string, offset)
  (string.getbyte(offset) << 8) | string.getbyte(offset + 1)
end

class SasiHddBuilder
  RECORD_SIZE = 256
  TABLE_OFFSET = 1024

  def initialize(record_count:, partitions:)
    @data = "\x00".b * (record_count * RECORD_SIZE)
    @data[TABLE_OFFSET, 16] =
      "X68K".b + [record_count, record_count, 0xAF50].pack("N3")
    partitions.each_with_index do |partition, index|
      entry = partition[:label].b.ljust(8, "\x00")[0, 8].dup
      entry << [partition.fetch(:flag, 2)].pack("C")
      entry << [partition[:start]].pack("N").byteslice(1, 3)
      entry << [partition[:count]].pack("N")
      @data[TABLE_OFFSET + 16 + index * 16, 16] = entry
    end
  end

  def write(path)
    File.binwrite(path, @data)
  end
end

class Pc98NhdBuilder
  SECTOR_SIZE = 512
  HEADER_SIZE = 512

  def initialize(cylinders:, heads:, sectors_per_track:)
    @cylinders = cylinders
    @heads = heads
    @sectors_per_track = sectors_per_track
    @total_sectors = cylinders * heads * sectors_per_track
    @partitions = {}
    @data = "\x00".b * (HEADER_SIZE + @total_sectors * SECTOR_SIZE)

    signature = "T98HDDIMAGE.R0".b + "\x00".b
    @data[0, signature.bytesize] = signature
    put_u32(0x110, HEADER_SIZE)
    put_u32(0x114, cylinders)
    put_u16(0x118, heads)
    put_u16(0x11A, sectors_per_track)
    put_u16(0x11C, SECTOR_SIZE)
    put_u16(0x11E, 0)
  end

  attr_reader :total_sectors

  def add_partition(number:, start_lba:, end_lba:, label: "MS-DOS")
    entry = "\x00".b * 4
    entry << "\x00".b * 4
    entry << chs(start_lba)
    entry << chs(end_lba)
    entry << label.b.ljust(16, "\x00")[0, 16]
    raise "invalid partition entry size" unless entry.bytesize == 32

    table = HEADER_SIZE + SECTOR_SIZE
    @data[table + (number - 1) * 32, 32] = entry
    @partitions[number] = { start_lba: start_lba, end_lba: end_lba }
  end

  def format_fat16(partition_number:, root_entries: 512)
    partition = @partitions.fetch(partition_number)
    start_lba = partition[:start_lba]
    partition_sectors = partition[:end_lba] - start_lba + 1
    raise "partition too large for 16-bit total sectors" if partition_sectors > 0xFFFF

    bytes_per_sector = SECTOR_SIZE
    sectors_per_cluster = 1
    reserved_sectors = 1
    fat_count = 2
    root_sectors = (root_entries * 32 + bytes_per_sector - 1) / bytes_per_sector
    fat_sectors = 1
    loop do
      overhead = reserved_sectors + fat_count * fat_sectors + root_sectors
      clusters = partition_sectors - overhead
      needed = ((clusters + 2) * 2 + bytes_per_sector - 1) / bytes_per_sector
      break if needed == fat_sectors

      fat_sectors = needed
    end

    overhead = reserved_sectors + fat_count * fat_sectors + root_sectors
    clusters = partition_sectors - overhead
    raise "partition is not FAT16" if clusters <= 4085

    offset = HEADER_SIZE + start_lba * bytes_per_sector
    boot = "\x00".b * bytes_per_sector
    boot.setbyte(0, 0xEB)
    boot.setbyte(1, 0x3C)
    boot.setbyte(2, 0x90)
    put_u16_into(boot, 0x0B, bytes_per_sector)
    boot.setbyte(0x0D, sectors_per_cluster)
    put_u16_into(boot, 0x0E, reserved_sectors)
    boot.setbyte(0x10, fat_count)
    put_u16_into(boot, 0x11, root_entries)
    put_u16_into(boot, 0x13, partition_sectors)
    boot.setbyte(0x15, 0xF8)
    put_u16_into(boot, 0x16, fat_sectors)
    put_u32_into(boot, 0x1C, start_lba)
    boot.setbyte(0x1FE, 0x55)
    boot.setbyte(0x1FF, 0xAA)
    @data[offset, bytes_per_sector] = boot

    fat = "\x00".b * (fat_sectors * bytes_per_sector)
    fat[0, 2] = [0xFFF8].pack("v")
    fat[2, 2] = [0xFFFF].pack("v")
    @data[offset + reserved_sectors * bytes_per_sector, fat.bytesize] = fat
    @data[offset + (reserved_sectors + fat_sectors) * bytes_per_sector,
          fat.bytesize] = fat
  end

  def write(path)
    File.binwrite(path, @data)
  end

  private

  def chs(lba)
    per_cylinder = @heads * @sectors_per_track
    cylinder = lba / per_cylinder
    remainder = lba % per_cylinder
    head = remainder / @sectors_per_track
    sector = remainder % @sectors_per_track
    raise "LBA outside NHD geometry" if cylinder >= @cylinders

    [sector, head, cylinder].pack("CCv")
  end

  def put_u16(offset, value)
    @data[offset, 2] = [value].pack("v")
  end

  def put_u32(offset, value)
    @data[offset, 4] = [value].pack("V")
  end

  def put_u16_into(target, offset, value)
    target[offset, 2] = [value].pack("v")
  end

  def put_u32_into(target, offset, value)
    target[offset, 4] = [value].pack("V")
  end
end

def make_sasi(path)
  SasiHddBuilder.new(
    record_count: 40_788,
    partitions: [
      { label: "Human68k", flag: 2, start: 33, count: 20_000 },
      { label: "Second", flag: 2, start: 20_033, count: 20_000 },
    ]
  ).write(path)
end

def make_pc98(path)
  builder = Pc98NhdBuilder.new(cylinders: 80, heads: 8, sectors_per_track: 17)
  builder.add_partition(number: 1, start_lba: 2, end_lba: 5_439)
  builder.add_partition(number: 2, start_lba: 5_440,
                        end_lba: builder.total_sectors - 1)
  builder.format_fat16(partition_number: 1)
  builder.format_fat16(partition_number: 2)
  builder.write(path)
end

def sasi_root_entry(path, start_record, name_body, name_ext)
  data = File.binread(path)
  partition_offset = start_record * SASI_RECORD
  bytes_per_sector = be16(data, partition_offset + 0x12)
  fat_count = data.getbyte(partition_offset + 0x15)
  reserved = be16(data, partition_offset + 0x16)
  root_entries = be16(data, partition_offset + 0x18)
  fat_sectors = data.getbyte(partition_offset + 0x1D)
  root_offset = partition_offset +
                (reserved + fat_count * fat_sectors) * bytes_per_sector

  root_entries.times do |index|
    raw = data.byteslice(root_offset + index * 32, 32)
    break if raw.getbyte(0).zero?
    next if raw.getbyte(0) == 0xE5

    body = raw.byteslice(0, 8).sub(/ +\z/n, "")
    ext = raw.byteslice(8, 3).sub(/ +\z/n, "")
    next unless body == name_body.b && ext == name_ext.b

    return {
      attr: raw.getbyte(11),
      time: raw.byteslice(22, 2).unpack1("v"),
      date: raw.byteslice(24, 2).unpack1("v"),
      cluster: raw.byteslice(26, 2).unpack1("v"),
      size: raw.byteslice(28, 4).unpack1("V"),
    }
  end
  nil
end

def test_sasi_hdd(tmp)
  path = File.join(tmp, "sasi.hdf")
  make_sasi(path)
  table_before = File.binread(path, 256, 1024)
  ipl_pattern = sdata(1024, 21)
  ipl_host = File.join(tmp, "sasi_ipl.bin")
  File.binwrite(ipl_host, ipl_pattern)

  _out, err, status = run_image(path, "mbr", ipl_host)
  check("mbr unformatted SASI exits 0") { status.exitstatus == 0 && err.empty? }
  check("mbr writes SASI IPL") { File.binread(path, 1024) == ipl_pattern }
  check("mbr keeps SASI partition table") do
    File.binread(path, 256, 1024) == table_before
  end
  _out, _err, status = run_image(path, "mbr")
  check("mbr SASI without IPL exits 2") { status.exitstatus == 2 }

  out, _err, status = run_image(path, "_b_read", "0x0")
  check("_b_read SASI record exits 0") do
    status.exitstatus == 0 && out.bytesize == 256 &&
      out.b == ipl_pattern.byteslice(0, 256).b
  end
  out, _err, status = run_image(path, "_b_read", "0x4")
  check("_b_read SASI partition table") do
    status.exitstatus == 0 && out.b == table_before.b
  end
  out, _err, status = run_image(path, "_b_read", "4", "2")
  check("_b_read SASI multiple records") do
    status.exitstatus == 0 && out.b == File.binread(path, 512, 1024).b
  end
  out, _err, status = run_image(path, "_b_read", "40788")
  check("_b_read SASI out of range exits 1") do
    status.exitstatus == 1 && out.empty?
  end

  _out, _err, status = run_image(path, "ls")
  check("unformatted SASI ls exits 1") { status.exitstatus == 1 }

  out, err, status = run_image(path, "format")
  check("format exits 0") { status.exitstatus == 0 }
  check("format message") { out.include?("Formatted Human68k FAT16 partition 1.") }
  check("format keeps partition table") do
    File.binread(path, 256, 1024) == table_before
  end
  check("format keeps IPL") { File.binread(path, 1024) == ipl_pattern }
  check("format produces empty root") do
    out, _err, status = run_image(path, "ls")
    status.exitstatus == 0 && out == "Directory of /\n\n"
  end

  _out, _err, status = run_partition(path, 2, "format")
  check("format partition 2 exits 0") { status.exitstatus == 0 }

  data = sdata(3000, 1)
  host = File.join(tmp, "DATA.BIN")
  File.binwrite(host, data)
  _out, _err, status = run_partition(path, 1, "put", host)
  check("SASI put exits 0") { status.exitstatus == 0 }
  out, _err, status = run_partition(path, 1, "ls")
  check("SASI ls shows file") do
    status.exitstatus == 0 && out.include?("DATA.BIN") && out.include?("3000")
  end
  got = File.join(tmp, "data_got.bin")
  _out, _err, status = run_image(path, "get", "DATA.BIN", got)
  check("SASI get exits 0") { status.exitstatus == 0 }
  check("SASI get content") { File.binread(got) == data }

  inside_data = sdata(1300, 2)
  inside_host = File.join(tmp, "INSIDE.TXT")
  File.binwrite(inside_host, inside_data)
  check("SASI mkdir") { run_image(path, "mkdir", "SUB").last.exitstatus == 0 }
  _out, _err, status = run_image(path, "put", inside_host, "SUB/")
  check("SASI put into directory") { status.exitstatus == 0 }
  out, _err, status = run_image(path, "ls", "SUB")
  check("SASI subdirectory listing") do
    status.exitstatus == 0 && out.include?("INSIDE.TXT")
  end
  inside_got = File.join(tmp, "inside_got.txt")
  _out, _err, status = run_image(path, "get", "SUB/INSIDE.TXT", inside_got)
  check("SASI subdirectory get") { status.exitstatus == 0 }
  check("SASI subdirectory content") { File.binread(inside_got) == inside_data }

  check("SASI rm") do
    run_image(path, "rm", "SUB/INSIDE.TXT").last.exitstatus == 0
  end
  check("SASI rmdir") { run_image(path, "rmdir", "SUB").last.exitstatus == 0 }

  second_data = sdata(700, 3)
  second_host = File.join(tmp, "ONLY2.BIN")
  File.binwrite(second_host, second_data)
  _out, _err, status = run_partition(path, 2, "put", second_host)
  check("SASI partition 2 put") { status.exitstatus == 0 }
  out, _err, status = run_partition(path, 1, "ls")
  check("SASI partition 1 does not see partition 2") do
    status.exitstatus == 0 && !out.include?("ONLY2.BIN")
  end
  out, _err, status = run_partition(path, 2, "ls")
  check("SASI partition 2 listing") do
    status.exitstatus == 0 && out.include?("ONLY2.BIN")
  end
  second_got = File.join(tmp, "only2_got.bin")
  _out, _err, status = run_partition(path, 2, "get", "ONLY2.BIN", second_got)
  check("SASI partition 2 get") { status.exitstatus == 0 }
  check("SASI partition 2 content") { File.binread(second_got) == second_data }

  _out, _err, status = run_partition(path, 3, "ls")
  check("SASI unallocated partition exits 1") { status.exitstatus == 1 }

  check("format partition 1 again") do
    run_partition(path, 1, "format").last.exitstatus == 0
  end
  out, _err, status = run_partition(path, 2, "ls")
  check("reformat keeps other partition") do
    status.exitstatus == 0 && out.include?("ONLY2.BIN")
  end
end

def test_pc98_hdd(tmp)
  path = File.join(tmp, "pc98.nhd")
  make_pc98(path)

  pc98_file = File.binread(path)
  out, _err, status = run_image(path, "_b_read", "0x0")
  check("_b_read NHD data sector 0") do
    status.exitstatus == 0 && out.bytesize == 512 &&
      out.b == pc98_file.byteslice(512, 512).b
  end
  out, _err, status = run_image(path, "_b_read", "0x1")
  check("_b_read NHD data sector 1") do
    status.exitstatus == 0 && out.b == pc98_file.byteslice(1024, 512).b
  end
  out, _err, status = run_image(path, "_b_read", "1", "0x2")
  check("_b_read NHD multiple sectors") do
    status.exitstatus == 0 && out.b == pc98_file.byteslice(1024, 1024).b
  end

  ipl_host = File.join(tmp, "pc98_ipl.bin")
  File.binwrite(ipl_host, sdata(1024, 20))
  before = Digest::SHA256.file(path).hexdigest
  _out, err, status = run_image(path, "mbr", ipl_host)
  check("mbr rejects PC-98 HDD") { status.exitstatus == 1 }
  check("mbr PC-98 rejection message") { err.include?("PC-98") }
  check("mbr PC-98 rejection leaves image unchanged") do
    Digest::SHA256.file(path).hexdigest == before
  end
  _out, err, status = run_raw("--pc98", path, "mbr", ipl_host)
  check("mbr rejects explicit --pc98") do
    status.exitstatus == 1 && err.include?("PC-98")
  end

  out, _err, status = run_image(path, "ls")
  check("NHD extension auto-detect") do
    status.exitstatus == 0 && out == "Directory of /\n\n"
  end
  out, _err, status = run_raw("--pc98", path, "ls")
  check("--pc98 explicit mode") do
    status.exitstatus == 0 && out == "Directory of /\n\n"
  end

  data = sdata(2500, 4)
  host = File.join(tmp, "PC.BIN")
  File.binwrite(host, data)
  _out, _err, status = run_image(path, "put", host)
  check("PC-98 put exits 0") { status.exitstatus == 0 }
  out, _err, status = run_image(path, "ls")
  check("PC-98 ls shows file") do
    status.exitstatus == 0 && out.include?("PC.BIN") && out.include?("2500")
  end
  got = File.join(tmp, "pc_got.bin")
  _out, _err, status = run_image(path, "get", "PC.BIN", got)
  check("PC-98 get exits 0") { status.exitstatus == 0 }
  check("PC-98 get content") { File.binread(got) == data }

  check("PC-98 mkdir") { run_image(path, "mkdir", "PCDIR").last.exitstatus == 0 }
  inside = File.join(tmp, "PCINSIDE.BIN")
  inside_data = sdata(900, 5)
  File.binwrite(inside, inside_data)
  check("PC-98 put into directory") do
    run_image(path, "put", inside, "PCDIR/").last.exitstatus == 0
  end
  inside_got = File.join(tmp, "pcinside_got.bin")
  _out, _err, status = run_image(path, "get", "PCDIR/PCINSIDE.BIN", inside_got)
  check("PC-98 subdirectory get") { status.exitstatus == 0 }
  check("PC-98 subdirectory content") { File.binread(inside_got) == inside_data }

  second_host = File.join(tmp, "PCONLY2.BIN")
  second_data = sdata(600, 6)
  File.binwrite(second_host, second_data)
  check("PC-98 partition 2 put") do
    run_partition(path, 2, "put", second_host).last.exitstatus == 0
  end
  out, _err, status = run_partition(path, 1, "ls")
  check("PC-98 partition isolation") do
    status.exitstatus == 0 && !out.include?("PCONLY2.BIN")
  end
  second_got = File.join(tmp, "pconly2_got.bin")
  _out, _err, status = run_partition(path, 2, "get", "PCONLY2.BIN", second_got)
  check("PC-98 partition 2 get") { status.exitstatus == 0 }
  check("PC-98 partition 2 content") { File.binread(second_got) == second_data }

  _out, _err, status = run_image(path, "format")
  check("format rejects PC-98 HDD") { status.exitstatus == 1 }

  xdf = File.join(tmp, "pc_source.xdf")
  pc_root_data = sdata(400, 13)
  pc_help_data = sdata(700, 14)
  pc_source = XdfBuilder.new
  pc_source.add_file(0, "Readme.TXT", pc_root_data)
  _pc_dir_offset, pc_dir_cluster = pc_source.add_dir(0, "Docs")
  pc_source.add_file(pc_dir_cluster, "Help.TXT", pc_help_data)
  pc_source.write(xdf)
  _out, _err, status = run_image(path, "xdf2hdf", xdf)
  check("xdf2hdf accepts PC-98 HDD") { status.exitstatus == 0 }
  out, _err, status = run_image(path, "ls")
  check("xdf2hdf PC-98 root listing") do
    status.exitstatus == 0 && out.include?("README.TXT") && out.include?("DOCS")
  end
  pc_got = File.join(tmp, "pc_xdf_got.bin")
  _out, _err, status = run_image(path, "get", "README.TXT", pc_got)
  check("xdf2hdf PC-98 8.3 conversion") { status.exitstatus == 0 }
  check("xdf2hdf PC-98 file content") { File.binread(pc_got) == pc_root_data }
  pc_help_got = File.join(tmp, "pc_help_got.bin")
  _out, _err, status = run_image(path, "get", "DOCS/HELP.TXT", pc_help_got)
  check("xdf2hdf PC-98 subdirectory") { status.exitstatus == 0 }
  check("xdf2hdf PC-98 subdirectory content") do
    File.binread(pc_help_got) == pc_help_data
  end

  long_xdf = File.join(tmp, "pc_long.xdf")
  long_builder = XdfBuilder.new
  long_builder.add_file(0, "LongFileNameA.TXT", "x")
  long_builder.write(long_xdf)
  before = Digest::SHA256.file(path).hexdigest
  _out, err, status = run_image(path, "xdf2hdf", long_xdf)
  check("xdf2hdf PC-98 long name exits 1") { status.exitstatus == 1 }
  check("xdf2hdf PC-98 long name message") { err.include?("filename too long") }
  check("xdf2hdf PC-98 failure leaves image unchanged") do
    Digest::SHA256.file(path).hexdigest == before
  end

  bad = File.join(tmp, "bad.nhd")
  File.binwrite(bad, "\x00".b * 4096)
  _out, err, status = run_image(bad, "ls")
  check(".NHD with invalid header exits 1") { status.exitstatus == 1 }
  check(".NHD with invalid header reports signature") { err.include?("NHD image signature") }
  _out, err, status = run_image(bad, "_b_read", "0")
  check("_b_read invalid NHD exits 1") { status.exitstatus == 1 }
  check("_b_read invalid NHD reports signature") { err.include?("NHD image signature") }
end

def source_xdf(path, root_data, added: false)
  builder = XdfBuilder.new
  builder.add_file(0, "ROOT.TXT", root_data, attr: 0x21,
                   time: 0x1234, date: 0x2345)
  _sub_offset, sub_cluster = builder.add_dir(0, "SUB1", time: 0x1111, date: 0x2222)
  builder.add_file(sub_cluster, "INSIDE.BIN", sdata(300, 7), attr: 0x20)
  _deep_offset, deep_cluster = builder.add_dir(
    sub_cluster, "DEEP", attr: 0x11, time: 0x3333, date: 0x4444
  )
  builder.add_file(deep_cluster, "DEEP.BIN", sdata(2048, 8), attr: 0x21,
                   time: 0x5555, date: 0x6666)
  builder.add_file(sub_cluster, "ADDED.TXT", sdata(100, 9)) if added
  builder.write(path)
end

def test_xdf2hdf(tmp)
  hdd = File.join(tmp, "target.hdf")
  make_sasi(hdd)
  check("prepare xdf2hdf target") { run_image(hdd, "format").last.exitstatus == 0 }

  keep_host = File.join(tmp, "KEEP.TXT")
  keep_data = sdata(50, 10)
  File.binwrite(keep_host, keep_data)
  check("put destination-only file") do
    run_image(hdd, "put", keep_host).last.exitstatus == 0
  end

  xdf = File.join(tmp, "source.xdf")
  root_data = sdata(120, 11)
  source_xdf(xdf, root_data)
  _out, _err, status = run_image(hdd, "xdf2hdf", xdf)
  check("xdf2hdf exits 0") { status.exitstatus == 0 }

  out, _err, status = run_image(hdd, "ls")
  check("xdf2hdf root listing") do
    status.exitstatus == 0 && out.include?("ROOT.TXT") && out.include?("SUB1")
  end
  check("xdf2hdf keeps destination-only file") { out.include?("KEEP.TXT") }
  out, _err, status = run_image(hdd, "ls", "SUB1")
  check("xdf2hdf recursive directory") do
    status.exitstatus == 0 && out.include?("INSIDE.BIN") && out.include?("DEEP")
  end
  deep_got = File.join(tmp, "deep_got.bin")
  _out, _err, status = run_image(hdd, "get", "SUB1/DEEP/DEEP.BIN", deep_got)
  check("xdf2hdf deep get exits 0") { status.exitstatus == 0 }
  check("xdf2hdf deep content") { File.binread(deep_got) == sdata(2048, 8) }

  entry = sasi_root_entry(hdd, 33, "ROOT", "TXT")
  check("xdf2hdf preserves attribute") { entry && entry[:attr] == 0x21 }
  check("xdf2hdf preserves time") { entry && entry[:time] == 0x1234 }
  check("xdf2hdf preserves date") { entry && entry[:date] == 0x2345 }
  sub_entry = sasi_root_entry(hdd, 33, "SUB1", "")
  check("xdf2hdf preserves directory attribute") do
    sub_entry && (sub_entry[:attr] & 0x10) != 0
  end

  updated_root = sdata(140, 12)
  source_xdf(xdf, updated_root, added: true)
  _out, _err, status = run_image(hdd, "xdf2hdf", xdf)
  check("xdf2hdf merge exits 0") { status.exitstatus == 0 }
  got = File.join(tmp, "root_got.bin")
  _out, _err, status = run_image(hdd, "get", "ROOT.TXT", got)
  check("xdf2hdf overwrites same-name file") do
    status.exitstatus == 0 && File.binread(got) == updated_root
  end
  out, _err, status = run_image(hdd, "ls")
  check("xdf2hdf merge keeps destination-only file") do
    status.exitstatus == 0 && out.include?("KEEP.TXT")
  end
  check("xdf2hdf merge does not duplicate names") do
    out.scan("ROOT.TXT").size == 1
  end
  out, _err, status = run_image(hdd, "ls", "SUB1")
  check("xdf2hdf merges directories") do
    status.exitstatus == 0 && out.include?("INSIDE.BIN") && out.include?("ADDED.TXT")
  end

  long_xdf = File.join(tmp, "long.xdf")
  long_builder = XdfBuilder.new
  long_builder.add_file(0, "LongFileNameA.TXT", "x")
  long_builder.write(long_xdf)
  before = Digest::SHA256.file(hdd).hexdigest
  _out, err, status = run_raw("--msdos", hdd, "xdf2hdf", long_xdf)
  check("xdf2hdf msdos long name exits 1") { status.exitstatus == 1 }
  check("xdf2hdf msdos long name message") { err.include?("filename too long") }
  check("xdf2hdf failure leaves image unchanged") do
    Digest::SHA256.file(hdd).hexdigest == before
  end

  fd = File.join(tmp, "fd.xdf")
  XdfBuilder.new.write(fd)
  _out, _err, status = run_image(fd, "xdf2hdf", xdf)
  check("xdf2hdf rejects XDF target") { status.exitstatus == 1 }
  _out, _err, status = run_image(fd, "format")
  check("format rejects XDF") { status.exitstatus == 1 }
end

def test_partipl(tmp)
  path = File.join(tmp, "partipl.hdf")
  make_sasi(path)
  table_before = File.binread(path, 256, 1024)
  first_offset = 33 * SASI_RECORD
  second_offset = 20_033 * SASI_RECORD
  second_before = File.binread(path, 1024, second_offset)

  ipl = sdata(1024, 30)
  ipl_host = File.join(tmp, "partipl.bin")
  File.binwrite(ipl_host, ipl)
  _out, err, status = run_image(path, "partipl", ipl_host)
  check("partipl first partition exits 0") { status.exitstatus == 0 && err.empty? }
  check("partipl first partition content") do
    File.binread(path, 1024, first_offset) == ipl
  end
  check("partipl keeps partition table") do
    File.binread(path, 256, 1024) == table_before
  end
  check("partipl keeps other partition") do
    File.binread(path, 1024, second_offset) == second_before
  end

  second_ipl = sdata(1024, 31)
  second_host = File.join(tmp, "partipl2.bin")
  File.binwrite(second_host, second_ipl)
  _out, _err, status = run_partition(path, 2, "partipl", second_host)
  check("partipl partition 2 exits 0") { status.exitstatus == 0 }
  check("partipl partition 2 content") do
    File.binread(path, 1024, second_offset) == second_ipl
  end
  check("partipl partition 2 keeps partition 1") do
    File.binread(path, 1024, first_offset) == ipl
  end

  bpb_ipl = sdata(1024, 32)
  bpb_host = File.join(tmp, "partipl_bpb.bin")
  File.binwrite(bpb_host, bpb_ipl)
  _out, _err, status = run_image(path, "partipl", bpb_host, "--bpb")
  check("partipl --bpb exits 0") { status.exitstatus == 0 }
  raw = File.binread(path, 1024, first_offset)
  check("partipl --bpb total sectors") do
    raw.byteslice(0x1A, 2).unpack1("n") == 5000
  end
  check("partipl --bpb physical sector") do
    raw.byteslice(0x1E, 4).unpack1("N") == 33
  end
  check("partipl --bpb keeps other IPL bytes") do
    raw.byteslice(0, 0x1A) == bpb_ipl.byteslice(0, 0x1A) &&
      raw.byteslice(0x1C, 2) == bpb_ipl.byteslice(0x1C, 2) &&
      raw.byteslice(0x22, 1024 - 0x22) == bpb_ipl.byteslice(0x22, 1024 - 0x22)
  end

  second_bpb_ipl = sdata(1024, 33)
  second_bpb_host = File.join(tmp, "partipl_bpb2.bin")
  File.binwrite(second_bpb_host, second_bpb_ipl)
  _out, _err, status = run_partition(path, 2, "partipl", "--bpb",
                                     second_bpb_host)
  check("partipl --bpb before IPL exits 0") { status.exitstatus == 0 }
  second_raw = File.binread(path, 1024, second_offset)
  check("partipl --bpb partition 2 physical sector") do
    second_raw.byteslice(0x1A, 2).unpack1("n") == 5000 &&
      second_raw.byteslice(0x1E, 4).unpack1("N") == 20_033
  end

  [1023, 1025].each do |size|
    bad_host = File.join(tmp, "partipl_bad#{size}.bin")
    File.binwrite(bad_host, sdata(size, 34))
    before = Digest::SHA256.file(path).hexdigest
    _out, err, status = run_image(path, "partipl", bad_host)
    check("partipl rejects #{size}-byte IPL") { status.exitstatus == 1 }
    check("partipl reports IPL size #{size}") { err.include?("exactly 1024 bytes") }
    check("partipl size failure leaves image unchanged #{size}") do
      Digest::SHA256.file(path).hexdigest == before
    end
  end

  xdf = File.join(tmp, "partipl.xdf")
  XdfBuilder.new.write(xdf)
  before = Digest::SHA256.file(xdf).hexdigest
  _out, err, status = run_image(xdf, "partipl", ipl_host)
  check("partipl rejects XDF") { status.exitstatus == 1 }
  check("partipl XDF rejection message") { err.include?(".HDF") }
  check("partipl XDF leaves image unchanged") do
    Digest::SHA256.file(xdf).hexdigest == before
  end

  nhd = File.join(tmp, "partipl.nhd")
  make_pc98(nhd)
  before = Digest::SHA256.file(nhd).hexdigest
  _out, _err, status = run_image(nhd, "partipl", ipl_host)
  check("partipl rejects NHD") { status.exitstatus == 1 }
  check("partipl NHD leaves image unchanged") do
    Digest::SHA256.file(nhd).hexdigest == before
  end

  _out, _err, status = run_partition(path, 3, "partipl", ipl_host)
  check("partipl unallocated partition exits 1") { status.exitstatus == 1 }
  _out, _err, status = run_partition(path, 16, "partipl", ipl_host)
  check("partipl partition 16 exits 2") { status.exitstatus == 2 }

  _out, _err, status = run_image(path, "partipl")
  check("partipl without IPL exits 2") { status.exitstatus == 2 }
  _out, _err, status = run_image(path, "partipl", ipl_host, "--bpb", "extra")
  check("partipl extra arguments exit 2") { status.exitstatus == 2 }
  _out, _err, status = run_image(path, "partipl", "--bpb", "--bpb")
  check("partipl duplicate --bpb exits 2") { status.exitstatus == 2 }
  _out, _err, status = run_image(path, "partipl", File.join(tmp, "missing.bin"))
  check("partipl missing IPL exits 1") { status.exitstatus == 1 }
end

Dir.mktmpdir("hudisk_hdd") do |tmp|
  test_sasi_hdd(tmp)
  test_pc98_hdd(tmp)
  test_xdf2hdf(tmp)
  test_partipl(tmp)
end

puts
puts "#{$checks} checks, #{$failures} failures"
exit($failures.zero? ? 0 : 1)
