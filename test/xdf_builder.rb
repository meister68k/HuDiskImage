#!/usr/bin/env ruby

class XdfBuilder
  SECTOR_SIZE  = 1024
  SECTOR_COUNT = 1232
  FAT1_START   = 1
  FAT2_START   = 3
  ROOT_START   = 5
  ROOT_ENTRIES = 192
  DATA_START   = 11
  ENTRY_SIZE   = 32
  MAX_CLUSTER  = 1222

  attr_reader :data

  def self.load(path)
    builder = allocate
    builder.instance_variable_set(:@data, File.binread(path))
    builder
  end

  def initialize
    @data = "\x00".b * (SECTOR_COUNT * SECTOR_SIZE)
    write_fat(0, 0xFFF)
    write_fat(1, 0xFFF)
  end

  def fat(cluster)
    offset = FAT1_START * SECTOR_SIZE + cluster + cluster / 2
    low = @data.getbyte(offset)
    high = @data.getbyte(offset + 1)
    if cluster.even?
      (low | (high << 8)) & 0x0FFF
    else
      ((low >> 4) | (high << 4)) & 0x0FFF
    end
  end

  def write_fat(cluster, value)
    [FAT1_START, FAT2_START].each do |sector|
      offset = sector * SECTOR_SIZE + cluster + cluster / 2
      low = @data.getbyte(offset)
      high = @data.getbyte(offset + 1)
      word = low | (high << 8)
      if cluster.even?
        word = (word & 0xF000) | (value & 0x0FFF)
      else
        word = (word & 0x000F) | ((value & 0x0FFF) << 4)
      end
      @data.setbyte(offset, word & 0xFF)
      @data.setbyte(offset + 1, (word >> 8) & 0xFF)
    end
  end

  def alloc(count)
    free = (2..MAX_CLUSTER).select { |cluster| fat(cluster).zero? }.first(count)
    raise "no space" if free.size < count
    free.each_cons(2) { |a, b| write_fat(a, b) }
    write_fat(free.last, 0xFFF) unless free.empty?
    free
  end

  def free_clusters(*clusters)
    clusters.flatten.each { |cluster| write_fat(cluster, 0) }
  end

  def cluster_offset(cluster)
    (DATA_START + cluster - 2) * SECTOR_SIZE
  end

  def write_chain(clusters, bytes)
    clusters.each_with_index do |cluster, index|
      chunk = bytes.byteslice(index * SECTOR_SIZE, SECTOR_SIZE) || "".b
      buffer = "\x00".b * SECTOR_SIZE
      buffer[0, chunk.bytesize] = chunk if chunk.bytesize.positive?
      @data[cluster_offset(cluster), SECTOR_SIZE] = buffer
    end
  end

  def cluster_chain(start_cluster)
    result = []
    cluster = start_cluster
    seen = {}
    while cluster >= 2 && cluster <= MAX_CLUSTER && !seen[cluster]
      seen[cluster] = true
      result << cluster
      next_cluster = fat(cluster)
      break unless next_cluster >= 2 && next_cluster <= 0xFF6
      cluster = next_cluster
    end
    result
  end

  def root_offset(index)
    ROOT_START * SECTOR_SIZE + index * ENTRY_SIZE
  end

  def root_raw(index)
    @data.byteslice(root_offset(index), ENTRY_SIZE)
  end

  def set_root_raw(index, raw)
    @data[root_offset(index), ENTRY_SIZE] = raw
  end

  def first_free_root
    ROOT_ENTRIES.times do |index|
      first = @data.getbyte(root_offset(index))
      return index if first.zero? || first == 0xE5
    end
    raise "root directory full"
  end

  def map_ascii_case(bytes, upper)
    result = []
    index = 0
    bytes = bytes.b
    while index < bytes.bytesize
      byte = bytes.getbyte(index)
      if (byte >= 0x81 && byte <= 0x9F) || (byte >= 0xE0 && byte <= 0xFC)
        result << byte
        if index + 1 < bytes.bytesize
          result << bytes.getbyte(index + 1)
          index += 2
        else
          index += 1
        end
      else
        if upper
          result << (byte >= 0x61 && byte <= 0x7A ? byte - 0x20 : byte)
        else
          result << (byte >= 0x41 && byte <= 0x5A ? byte + 0x20 : byte)
        end
        index += 1
      end
    end
    result.pack("C*")
  end

  def ascii_upper(bytes)
    map_ascii_case(bytes, true)
  end

  def fold(bytes)
    map_ascii_case(bytes, false)
  end

  def pad(bytes, length, fill)
    bytes = bytes.b
    return bytes.byteslice(0, length) if bytes.bytesize >= length
    bytes + fill.b * (length - bytes.bytesize)
  end

  def encode_name(name, msdos: false)
    bytes = name.encode("CP932").b
    dot = bytes.rindex(".".b)
    if dot.nil?
      body = bytes
      ext = "".b
    else
      body = bytes.byteslice(0, dot)
      ext = bytes.byteslice(dot + 1, bytes.bytesize - dot - 1) || "".b
    end

    if msdos
      body = ascii_upper(body)
      ext = ascii_upper(ext)
      {
        name8: pad(body, 8, " "),
        ext3: pad(ext, 3, " "),
        extarea: "\x00".b * 10,
      }
    else
      rest = body.bytesize > 8 ? body.byteslice(8, 10) : "".b
      {
        name8: pad(body, 8, " "),
        ext3: pad(ext, 3, " "),
        extarea: pad(rest, 10, "\x00"),
      }
    end
  end

  def build_entry(struct, attr:, cluster:, size:, deleted: false, time: 0, date: 0)
    name8 = struct[:name8].b.dup
    name8.setbyte(0, 0x05) if name8.getbyte(0) == 0xE5
    entry = "\x00".b * ENTRY_SIZE
    entry[0, 8] = name8
    entry[8, 3] = struct[:ext3].b
    entry.setbyte(11, attr)
    entry[12, 10] = struct[:extarea].b
    entry[22, 2] = [time].pack("v")
    entry[24, 2] = [date].pack("v")
    entry[26, 2] = [cluster].pack("v")
    entry[28, 4] = [size].pack("V")
    entry.setbyte(0, 0xE5) if deleted
    entry
  end

  def dot_struct(name)
    {
      name8: pad(name.b, 8, " "),
      ext3: "   ".b,
      extarea: "\x00".b * 10,
    }
  end

  def add_root_file(name, bytes, attr: 0x20, msdos: false, deleted: false)
    bytes = bytes.b
    count = (bytes.bytesize + SECTOR_SIZE - 1) / SECTOR_SIZE
    clusters = alloc(count)
    write_chain(clusters, bytes)
    struct = encode_name(name, msdos: msdos)
    index = first_free_root
    set_root_raw(index, build_entry(struct, attr: attr, cluster: clusters.first || 0,
                                    size: bytes.bytesize, deleted: deleted))
    index
  end

  def add_root_dir(name, msdos: false, deleted: false)
    cluster = alloc(1).first
    buffer = "\x00".b * SECTOR_SIZE
    buffer[0, ENTRY_SIZE] = build_entry(dot_struct("."), attr: 0x10, cluster: cluster, size: 0)
    buffer[ENTRY_SIZE, ENTRY_SIZE] = build_entry(dot_struct(".."), attr: 0x10, cluster: 0, size: 0)
    @data[cluster_offset(cluster), SECTOR_SIZE] = buffer
    struct = encode_name(name, msdos: msdos)
    index = first_free_root
    set_root_raw(index, build_entry(struct, attr: 0x10, cluster: cluster, size: 0, deleted: deleted))
    [index, cluster]
  end

  def dir_slot_offsets(parent_cluster)
    if parent_cluster.zero?
      (0...ROOT_ENTRIES).map { |index| root_offset(index) }
    else
      offsets = []
      cluster = parent_cluster
      seen = {}
      while cluster >= 2 && cluster <= MAX_CLUSTER && !seen[cluster]
        seen[cluster] = true
        base = cluster_offset(cluster)
        (SECTOR_SIZE / ENTRY_SIZE).times do |index|
          offsets << base + index * ENTRY_SIZE
        end
        next_cluster = fat(cluster)
        break unless next_cluster >= 2 && next_cluster <= 0xFF6
        cluster = next_cluster
      end
      offsets
    end
  end

  def first_free_slot(parent_cluster)
    dir_slot_offsets(parent_cluster).each do |offset|
      first = @data.getbyte(offset)
      return offset if first.zero? || first == 0xE5
    end
    raise "directory full"
  end

  def add_file(parent_cluster, name, bytes, attr: 0x20, msdos: false,
               deleted: false, time: 0, date: 0)
    bytes = bytes.b
    count = (bytes.bytesize + SECTOR_SIZE - 1) / SECTOR_SIZE
    clusters = alloc(count)
    write_chain(clusters, bytes) unless clusters.empty?
    struct = encode_name(name, msdos: msdos)
    offset = first_free_slot(parent_cluster)
    @data[offset, ENTRY_SIZE] = build_entry(
      struct, attr: attr, cluster: clusters.first || 0, size: bytes.bytesize,
      deleted: deleted, time: time, date: date
    )
    offset
  end

  def add_dir(parent_cluster, name, msdos: false, deleted: false,
              attr: 0x10, time: 0, date: 0)
    cluster = alloc(1).first
    buffer = "\x00".b * SECTOR_SIZE
    buffer[0, ENTRY_SIZE] = build_entry(
      dot_struct("."), attr: 0x10, cluster: cluster, size: 0, time: time, date: date
    )
    buffer[ENTRY_SIZE, ENTRY_SIZE] = build_entry(
      dot_struct(".."), attr: 0x10, cluster: parent_cluster, size: 0, time: time, date: date
    )
    @data[cluster_offset(cluster), SECTOR_SIZE] = buffer
    struct = encode_name(name, msdos: msdos)
    offset = first_free_slot(parent_cluster)
    @data[offset, ENTRY_SIZE] = build_entry(
      struct, attr: attr, cluster: cluster, size: 0, deleted: deleted, time: time, date: date
    )
    [offset, cluster]
  end

  def add_volume_label(name, msdos: false)
    struct = encode_name(name, msdos: msdos)
    index = first_free_root
    set_root_raw(index, build_entry(struct, attr: 0x08, cluster: 0, size: 0))
    index
  end

  def trim(bytes)
    string = bytes.b
    null = string.index("\x00".b)
    string = string.byteslice(0, null) if null
    while string.bytesize.positive? && string.getbyte(-1) == 0x20
      string = string.byteslice(0, string.bytesize - 1)
    end
    string
  end

  def decode_raw(raw, msdos: false)
    attr = raw.getbyte(11)
    name8 = raw.byteslice(0, 8).dup
    name8.setbyte(0, 0xE5) if name8.getbyte(0) == 0x05
    ext3 = raw.byteslice(8, 3)
    body = trim(name8)
    ext = trim(ext3)
    if !msdos && name8.getbyte(7) != 0x20
      body += trim(raw.byteslice(12, 10))
    end
    name = ext.empty? ? body : body + ".".b + ext
    {
      name: name.b,
      attr: attr,
      is_dir: (attr & 0x10) != 0,
      is_vol: (attr & 0x08) != 0,
      cluster: raw.byteslice(26, 2).unpack1("v"),
      size: raw.byteslice(28, 4).unpack1("V"),
      deleted: raw.getbyte(0) == 0xE5,
    }
  end

  def root_entries(msdos: false)
    result = []
    ROOT_ENTRIES.times do |index|
      raw = root_raw(index)
      break if raw.getbyte(0).zero?
      next if raw.getbyte(0) == 0xE5
      result << decode_raw(raw, msdos: msdos).merge(index: index)
    end
    result
  end

  def find_root(name, msdos: false)
    target = fold(name.encode("CP932").b)
    root_entries(msdos: msdos).find do |entry|
      fold(entry[:name]) == target
    end
  end

  def boot_pattern(bytes)
    @data[0, bytes.bytesize] = bytes.b
  end

  def boot_bytes(length)
    @data.byteslice(0, length)
  end

  def write(path)
    File.binwrite(path, @data)
  end
end
