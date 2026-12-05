#!/usr/bin/env ruby

class AppError < StandardError; end
class UsageError < StandardError; end

class HuDiskImage
  SECTOR_SIZE  = 1024
  SECTOR_COUNT = 1232
  IMAGE_SIZE   = 1_261_568

  FAT1_START   = 1
  FAT2_START   = 3
  ROOT_START   = 5
  ROOT_SECTORS = 6
  ROOT_ENTRIES = 192
  DATA_START   = 11
  ENTRY_SIZE   = 32
  MAX_CLUSTER  = 1222

  def initialize(image, msdos)
    @image = image
    @msdos = msdos
    @dirty = false

    begin
      @data = File.binread(image)
    rescue SystemCallError => e
      raise AppError, "cannot open image: #{e.message}"
    end
    unless @data.bytesize == IMAGE_SIZE
      raise AppError, "invalid image size: #{@data.bytesize}"
    end
  end

  def run(command, args)
    case command
    when "ls"
      raise UsageError if args.size > 1
      cmd_ls(args[0])
    when "put"
      raise UsageError unless (1..2).cover?(args.size)
      with_transaction { cmd_put(args[0], args[1]) }
      save!
    when "get"
      raise UsageError unless (1..2).cover?(args.size)
      cmd_get(args[0], args[1])
    when "cat"
      raise UsageError if args.empty?
      cmd_cat(args)
    when "mkdir"
      raise UsageError if args.empty?
      args.each do |arg|
        with_transaction { cmd_mkdir(arg) }
        save!
      end
    when "rmdir"
      raise UsageError if args.empty?
      args.each do |arg|
        with_transaction { cmd_rmdir(arg) }
        save!
      end
    when "rm"
      raise UsageError if args.empty?
      args.each do |arg|
        with_transaction { cmd_rm(arg) }
        save!
      end
    else
      raise UsageError
    end
  end

  private

  def with_transaction
    backup = @data.dup
    begin
      yield
    rescue StandardError
      @data = backup
      raise
    end
    @dirty = true
  end

  def save!
    return unless @dirty
    fat_size = 2 * SECTOR_SIZE
    @data[FAT2_START * SECTOR_SIZE, fat_size] =
      @data[FAT1_START * SECTOR_SIZE, fat_size]
    begin
      File.binwrite(@image, @data)
    rescue SystemCallError => e
      raise AppError, "cannot write image: #{e.message}"
    end
    @dirty = false
  end

  def parse_path(path)
    raise AppError, "invalid pathname" if path.nil? || path.empty?
    raise AppError, "drive letter not supported" if path.include?(":")

    parts = path.split(%r{[/\\]+})
    normalized = []
    parts.each do |part|
      next if part.empty?
      if part == "."
        next
      elsif part == ".."
        normalized.pop unless normalized.empty?
      else
        normalized << part
      end
    end
    normalized
  end

  def display_path(path)
    components = parse_path(path)
    "/" + components.join("/")
  end

  def cluster_offset(cluster)
    (DATA_START + cluster - 2) * SECTOR_SIZE
  end

  def valid_cluster?(cluster)
    cluster >= 2 && cluster <= MAX_CLUSTER
  end

  def fat_read(cluster)
    offset = FAT1_START * SECTOR_SIZE + cluster + cluster / 2
    low = @data.getbyte(offset)
    high = @data.getbyte(offset + 1)
    if cluster.even?
      (low | (high << 8)) & 0x0FFF
    else
      ((low >> 4) | (high << 4)) & 0x0FFF
    end
  end

  def fat_write(cluster, value)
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

  def alloc_clusters(count)
    return [] if count <= 0
    free = []
    (2..MAX_CLUSTER).each do |cluster|
      free << cluster if fat_read(cluster).zero?
      break if free.size == count
    end
    raise AppError, "no space on image" if free.size < count

    free.each_cons(2) { |a, b| fat_write(a, b) }
    fat_write(free.last, 0xFFF)
    free
  end

  def free_chain(start_cluster)
    cluster = start_cluster
    seen = {}
    while valid_cluster?(cluster) && !seen[cluster]
      seen[cluster] = true
      next_cluster = fat_read(cluster)
      fat_write(cluster, 0)
      break unless next_cluster >= 2 && next_cluster <= 0xFF6
      cluster = next_cluster
    end
  end

  def chain_clusters(start_cluster, limit = nil)
    result = []
    cluster = start_cluster
    seen = {}
    while valid_cluster?(cluster)
      raise AppError, "invalid FAT chain" if seen[cluster]
      seen[cluster] = true
      result << cluster
      break if limit && result.size >= limit
      next_cluster = fat_read(cluster)
      break unless next_cluster >= 2 && next_cluster <= 0xFF6
      cluster = next_cluster
    end
    if limit && result.size < limit
      raise AppError, "invalid FAT chain"
    end
    result
  end

  def last_cluster(start_cluster)
    cluster = start_cluster
    seen = {}
    loop do
      raise AppError, "invalid FAT chain" if seen[cluster]
      seen[cluster] = true
      next_cluster = fat_read(cluster)
      return cluster unless next_cluster >= 2 && next_cluster <= 0xFF6
      cluster = next_cluster
    end
  end

  def each_slot(dir_cluster)
    if dir_cluster.zero?
      ROOT_ENTRIES.times do |index|
        offset = ROOT_START * SECTOR_SIZE + index * ENTRY_SIZE
        yield offset, @data.byteslice(offset, ENTRY_SIZE)
      end
    else
      cluster = dir_cluster
      seen = {}
      while valid_cluster?(cluster) && !seen[cluster]
        seen[cluster] = true
        base = cluster_offset(cluster)
        (SECTOR_SIZE / ENTRY_SIZE).times do |index|
          offset = base + index * ENTRY_SIZE
          yield offset, @data.byteslice(offset, ENTRY_SIZE)
        end
        next_cluster = fat_read(cluster)
        break unless next_cluster >= 2 && next_cluster <= 0xFF6
        cluster = next_cluster
      end
    end
  end

  def trim_spaces(bytes)
    string = bytes.b
    while string.bytesize.positive? && string.getbyte(-1) == 0x20
      string = string.byteslice(0, string.bytesize - 1)
    end
    string
  end

  def trim_name(bytes)
    string = bytes.b
    null = string.index("\x00".b)
    string = string.byteslice(0, null) if null
    trim_spaces(string)
  end

  def decode_entry(offset, raw)
    attr = raw.getbyte(11)
    name8 = raw.byteslice(0, 8).dup
    name8.setbyte(0, 0xE5) if name8.getbyte(0) == 0x05
    ext3 = raw.byteslice(8, 3)

    body = trim_name(name8)
    ext = trim_name(ext3)
    unless @msdos
      if name8.getbyte(7) != 0x20
        extra = trim_name(raw.byteslice(12, 10))
        body = body + extra
      end
    end

    name = ext.empty? ? body : body + ".".b + ext
    {
      offset: offset,
      name: name.b,
      attr: attr,
      is_dir: (attr & 0x10) != 0,
      is_vol: (attr & 0x08) != 0,
      cluster: raw.byteslice(26, 2).unpack1("v"),
      size: raw.byteslice(28, 4).unpack1("V"),
    }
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

  def fold_ascii(bytes)
    map_ascii_case(bytes, false)
  end

  def name_match?(entry_name, target)
    fold_ascii(entry_name) == fold_ascii(target)
  end

  def to_cp932(text)
    text.encode("CP932").b
  rescue Encoding::UndefinedConversionError, Encoding::InvalidByteSequenceError
    raise AppError, "invalid filename encoding"
  end

  def find_entry(parent_cluster, name)
    target = to_cp932(name)
    matches = []
    each_slot(parent_cluster) do |offset, raw|
      first = raw.getbyte(0)
      break if first.zero?
      next if first == 0xE5
      entry = decode_entry(offset, raw)
      next unless name_match?(entry[:name], target)
      matches << entry
      break unless @msdos
    end
    return nil if matches.empty?
    if matches.size > 1
      raise AppError, "ambiguous filename: #{name}"
    end
    matches.first
  end

  def resolve_dir_from_components(components)
    cluster = 0
    components.each do |component|
      entry = find_entry(cluster, component)
      raise AppError, "not found: #{component}" unless entry
      raise AppError, "not a directory: #{component}" unless entry[:is_dir]
      cluster = entry[:cluster]
    end
    cluster
  end

  def resolve_dir(path)
    resolve_dir_from_components(parse_path(path))
  end

  def resolve_entry(path)
    components = parse_path(path)
    raise AppError, "invalid pathname" if components.empty?
    parent = resolve_dir_from_components(components[0...-1])
    name = components.last
    entry = find_entry(parent, name)
    raise AppError, "not found: #{name}" unless entry
    [parent, entry]
  end

  def lookup_entry(path)
    components = parse_path(path)
    return nil if components.empty?
    parent = resolve_dir_from_components(components[0...-1])
    find_entry(parent, components.last)
  end

  def pad(bytes, length, fill)
    bytes = bytes.b
    if bytes.bytesize >= length
      bytes.byteslice(0, length)
    else
      bytes + fill.b * (length - bytes.bytesize)
    end
  end

  def validate_name_bytes(bytes)
    bytes.each_byte do |b|
      if b < 0x20 || b == 0x7F || b == 0x20 || b == 0x2A || b == 0x3F
        raise AppError, "invalid filename"
      end
    end
  end

  def ascii_upper(bytes)
    map_ascii_case(bytes, true)
  end

  def encode_name(name)
    bytes = to_cp932(name)
    raise AppError, "invalid filename" if bytes.empty?
    raise AppError, "invalid filename" if bytes == ".".b || bytes == "..".b

    dot = bytes.rindex(".".b)
    if dot.nil?
      body = bytes
      ext = "".b
    elsif dot.zero?
      raise AppError, "invalid filename"
    else
      body = bytes.byteslice(0, dot)
      ext = bytes.byteslice(dot + 1, bytes.bytesize - dot - 1) || "".b
    end
    raise AppError, "invalid filename" if body.empty?
    validate_name_bytes(body)
    validate_name_bytes(ext)

    if @msdos
      body = ascii_upper(body)
      ext = ascii_upper(ext)
      raise AppError, "filename too long" if body.bytesize > 8 || ext.bytesize > 3
      name8 = pad(body, 8, " ")
      ext3 = pad(ext, 3, " ")
      extarea = "\x00".b * 10
    else
      raise AppError, "filename too long" if body.bytesize > 18 || ext.bytesize > 3
      name8 = pad(body, 8, " ")
      ext3 = pad(ext, 3, " ")
      rest = body.bytesize > 8 ? body.byteslice(8, 10) : "".b
      extarea = pad(rest, 10, "\x00")
    end

    { name8: name8, ext3: ext3, extarea: extarea }
  end

  def time_fields(now = Time.now)
    year = now.year - 1980
    year = 0 if year < 0
    year = 127 if year > 127
    date = ((year & 0x7F) << 9) | ((now.month & 0x0F) << 5) | (now.day & 0x1F)
    time = ((now.hour & 0x1F) << 11) | ((now.min & 0x3F) << 5) | ((now.sec / 2) & 0x1F)
    [time, date]
  end

  def build_entry(struct, attr, cluster, size)
    name8 = struct[:name8].b.dup
    name8.setbyte(0, 0x05) if name8.getbyte(0) == 0xE5
    entry = "\x00".b * ENTRY_SIZE
    entry[0, 8] = name8
    entry[8, 3] = struct[:ext3].b
    entry.setbyte(11, attr)
    entry[12, 10] = struct[:extarea].b
    time, date = time_fields
    entry[22, 2] = [time].pack("v")
    entry[24, 2] = [date].pack("v")
    entry[26, 2] = [cluster].pack("v")
    entry[28, 4] = [size].pack("V")
    entry
  end

  def dot_struct(name)
    {
      name8: pad(name.b, 8, " "),
      ext3: "   ".b,
      extarea: "\x00".b * 10,
    }
  end

  def write_file_data(bytes)
    bytes = bytes.b
    count = (bytes.bytesize + SECTOR_SIZE - 1) / SECTOR_SIZE
    clusters = alloc_clusters(count)
    clusters.each_with_index do |cluster, index|
      chunk = bytes.byteslice(index * SECTOR_SIZE, SECTOR_SIZE) || "".b
      buffer = "\x00".b * SECTOR_SIZE
      buffer[0, chunk.bytesize] = chunk
      @data[cluster_offset(cluster), SECTOR_SIZE] = buffer
    end
    [clusters.first || 0, bytes.bytesize]
  end

  def read_file(entry)
    size = entry[:size]
    return "".b if size.zero?
    count = (size + SECTOR_SIZE - 1) / SECTOR_SIZE
    clusters = chain_clusters(entry[:cluster], count)
    buffer = "".b
    clusters.each do |cluster|
      buffer << @data.byteslice(cluster_offset(cluster), SECTOR_SIZE)
    end
    buffer.byteslice(0, size)
  end

  def add_dir_entry(parent_cluster, struct, attr, cluster, size)
    each_slot(parent_cluster) do |offset, raw|
      first = raw.getbyte(0)
      if first.zero? || first == 0xE5
        @data[offset, ENTRY_SIZE] = build_entry(struct, attr, cluster, size)
        return offset
      end
    end

    raise AppError, "no space in root directory" if parent_cluster.zero?

    new_cluster = alloc_clusters(1).first
    @data[cluster_offset(new_cluster), SECTOR_SIZE] = "\x00".b * SECTOR_SIZE
    previous = last_cluster(parent_cluster)
    fat_write(previous, new_cluster)
    fat_write(new_cluster, 0xFFF)
    offset = cluster_offset(new_cluster)
    @data[offset, ENTRY_SIZE] = build_entry(struct, attr, cluster, size)
    offset
  end

  def update_entry(offset, cluster, size)
    time, date = time_fields
    @data[offset + 22, 2] = [time].pack("v")
    @data[offset + 24, 2] = [date].pack("v")
    @data[offset + 26, 2] = [cluster].pack("v")
    @data[offset + 28, 4] = [size].pack("V")
  end

  def read_host_file(path)
    File.binread(path)
  rescue SystemCallError => e
    raise AppError, "cannot open file: #{e.message}"
  end

  def basename_host(path)
    parts = path.split(%r{[/\\]+}).reject(&:empty?)
    raise AppError, "invalid file name" if parts.empty?
    parts.last
  end

  def host_name(bytes)
    string = bytes.dup.force_encoding("CP932")
    return string.encode("UTF-8") if string.valid_encoding?
    bytes
  end

  def create_file(parent_cluster, name, data)
    struct = encode_name(name)
    start_cluster, size = write_file_data(data)
    add_dir_entry(parent_cluster, struct, 0x20, start_cluster, size)
  end

  def overwrite_file(entry, data)
    old_cluster = entry[:cluster]
    start_cluster, size = write_file_data(data)
    update_entry(entry[:offset], start_cluster, size)
    free_chain(old_cluster)
  end

  def create_or_overwrite(parent_cluster, name, data)
    entry = find_entry(parent_cluster, name)
    if entry
      raise AppError, "cannot overwrite directory" if entry[:is_dir]
      raise AppError, "cannot overwrite volume label" if entry[:is_vol]
      overwrite_file(entry, data)
    else
      create_file(parent_cluster, name, data)
    end
  end

  def cmd_ls(path)
    path ||= "/"
    cluster = resolve_dir(path)
    entries = []
    each_slot(cluster) do |offset, raw|
      first = raw.getbyte(0)
      break if first.zero?
      next if first == 0xE5
      entries << decode_entry(offset, raw)
    end
    entries.sort_by! { |entry| entry[:name] }

    $stdout.binmode
    $stdout.write("Directory of #{display_path(path)}\n\n")
    entries.each do |entry|
      if entry[:is_dir]
        $stdout.write("<DIR>".ljust(15))
      elsif entry[:is_vol]
        $stdout.write("<VOL>".ljust(15))
      else
        $stdout.write(entry[:size].to_s.rjust(14))
        $stdout.write(" ")
      end
      $stdout.write(entry[:name])
      $stdout.write("\n")
    end
  end

  def cmd_put(file, image_path)
    data = read_host_file(file)
    host_base = basename_host(file)

    if image_path.nil?
      create_or_overwrite(0, host_base, data)
    elsif image_path.end_with?("/") || image_path.end_with?("\\")
      parent = resolve_dir(image_path)
      create_or_overwrite(parent, host_base, data)
    else
      entry = lookup_entry(image_path)
      if entry
        if entry[:is_dir]
          create_or_overwrite(entry[:cluster], host_base, data)
        elsif entry[:is_vol]
          raise AppError, "cannot overwrite volume label"
        else
          overwrite_file(entry, data)
        end
      else
        components = parse_path(image_path)
        name = components.pop
        parent = resolve_dir_from_components(components)
        create_or_overwrite(parent, name, data)
      end
    end
  end

  def cmd_get(path, dest)
    _parent, entry = resolve_entry(path)
    raise AppError, "is a directory" if entry[:is_dir]
    raise AppError, "cannot get volume label" if entry[:is_vol]

    data = read_file(entry)
    stored = host_name(entry[:name])
    if dest.nil?
      dest = stored
    elsif File.directory?(dest)
      dest = File.join(dest, stored)
    end

    begin
      File.binwrite(dest, data)
    rescue SystemCallError => e
      raise AppError, "cannot write file: #{e.message}"
    end
  end

  def cmd_cat(paths)
    buffers = paths.map do |path|
      _parent, entry = resolve_entry(path)
      raise AppError, "is a directory: #{path}" if entry[:is_dir]
      raise AppError, "cannot read volume label: #{path}" if entry[:is_vol]
      read_file(entry)
    end

    $stdout.binmode
    $stdout.write(buffers.join)
  end

  def cmd_mkdir(path)
    components = parse_path(path)
    raise AppError, "invalid pathname" if components.empty?
    name = components.pop
    parent = resolve_dir_from_components(components)
    raise AppError, "file exists" if find_entry(parent, name)

    struct = encode_name(name)
    cluster = alloc_clusters(1).first
    base = cluster_offset(cluster)
    @data[base, SECTOR_SIZE] = "\x00".b * SECTOR_SIZE
    @data[base, ENTRY_SIZE] = build_entry(dot_struct("."), 0x10, cluster, 0)
    @data[base + ENTRY_SIZE, ENTRY_SIZE] = build_entry(dot_struct(".."), 0x10, parent, 0)
    add_dir_entry(parent, struct, 0x10, cluster, 0)
  end

  def cmd_rmdir(path)
    components = parse_path(path)
    raise AppError, "cannot remove root directory" if components.empty?
    name = components.pop
    parent = resolve_dir_from_components(components)
    entry = find_entry(parent, name)
    raise AppError, "not found: #{name}" unless entry
    raise AppError, "not a directory" unless entry[:is_dir]

    empty = true
    each_slot(entry[:cluster]) do |offset, raw|
      first = raw.getbyte(0)
      break if first.zero?
      next if first == 0xE5
      child = decode_entry(offset, raw)
      next if child[:name] == ".".b || child[:name] == "..".b
      empty = false
      break
    end
    raise AppError, "directory not empty" unless empty

    free_chain(entry[:cluster])
    @data.setbyte(entry[:offset], 0xE5)
  end

  def cmd_rm(path)
    _parent, entry = resolve_entry(path)
    raise AppError, "is a directory" if entry[:is_dir]
    raise AppError, "cannot remove volume label" if entry[:is_vol]

    free_chain(entry[:cluster])
    @data.setbyte(entry[:offset], 0xE5)
  end
end

USAGE = "usage: ruby HuDiskImage.rb [--msdos] IMAGE COMMAND [ARGS...]"

begin
  argv = ARGV.dup
  msdos = false

  if argv.first == "--msdos"
    msdos = true
    argv.shift
  elsif argv.first&.start_with?("--")
    raise UsageError
  end

  raise UsageError if argv.size < 2
  image = argv.shift
  command = argv.shift
  args = argv

  disk = HuDiskImage.new(image, msdos)
  disk.run(command, args)
rescue UsageError
  warn USAGE
  exit 2
rescue AppError => e
  warn "HuDiskImage: #{e.message}"
  exit 1
end
