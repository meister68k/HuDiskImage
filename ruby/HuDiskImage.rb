#!/usr/bin/env ruby

module HuDiskImage
  class Error < StandardError; end
  class UsageError < StandardError; end

  module Layout
    SECTOR_SIZE  = 1024
    SECTOR_COUNT = 1232
    IMAGE_SIZE   = 1_261_568

    FAT1_START   = 1
    FAT2_START   = 3
    FAT_SECTORS  = 2
    ROOT_START   = 5
    ROOT_SECTORS = 6
    ROOT_ENTRIES = 192
    DATA_START   = 11
    ENTRY_SIZE   = 32

    FIRST_CLUSTER = 2
    MAX_CLUSTER   = 1222
    FAT_END_MIN   = 0xFF8
    FAT_CHAIN_MAX = 0xFF6
    FAT_END       = 0xFFF
  end

  class DiskImage
    def initialize(path)
      @path = path
      @dirty = false
      begin
        @data = File.binread(path)
      rescue SystemCallError => e
        raise Error, "cannot open image: #{e.message}"
      end
      unless @data.bytesize == Layout::IMAGE_SIZE
        raise Error, "invalid image size: #{@data.bytesize}"
      end
    end

    def bytes(offset, length)
      @data.byteslice(offset, length)
    end

    def byte(offset)
      @data.getbyte(offset)
    end

    def write_bytes(offset, data)
      @data[offset, data.bytesize] = data.b
      @dirty = true
    end

    def set_byte(offset, value)
      @data.setbyte(offset, value)
      @dirty = true
    end

    def copy(source_offset, dest_offset, length)
      @data[dest_offset, length] = @data.byteslice(source_offset, length)
      @dirty = true
    end

    def transaction
      backup = @data.dup
      was_dirty = @dirty
      begin
        yield
      rescue StandardError
        @data = backup
        @dirty = was_dirty
        raise
      end
      @dirty = true
    end

    def dirty?
      @dirty
    end

    def save
      return unless @dirty
      begin
        File.binwrite(@path, @data)
      rescue SystemCallError => e
        raise Error, "cannot write image: #{e.message}"
      end
      @dirty = false
    end
  end

  class Fat12
    def initialize(disk)
      @disk = disk
    end

    def read(cluster)
      offset = fat_offset(Layout::FAT1_START, cluster)
      low = @disk.byte(offset)
      high = @disk.byte(offset + 1)
      if cluster.even?
        (low | (high << 8)) & 0x0FFF
      else
        ((low >> 4) | (high << 4)) & 0x0FFF
      end
    end

    def write(cluster, value)
      [Layout::FAT1_START, Layout::FAT2_START].each do |sector|
        offset = fat_offset(sector, cluster)
        low = @disk.byte(offset)
        high = @disk.byte(offset + 1)
        word = low | (high << 8)
        if cluster.even?
          word = (word & 0xF000) | (value & 0x0FFF)
        else
          word = (word & 0x000F) | ((value & 0x0FFF) << 4)
        end
        @disk.set_byte(offset, word & 0xFF)
        @disk.set_byte(offset + 1, (word >> 8) & 0xFF)
      end
    end

    def valid?(cluster)
      cluster >= Layout::FIRST_CLUSTER && cluster <= Layout::MAX_CLUSTER
    end

    def chain_end?(value)
      value >= Layout::FAT_END_MIN
    end

    def alloc(count)
      return [] if count <= 0
      free = []
      (Layout::FIRST_CLUSTER..Layout::MAX_CLUSTER).each do |cluster|
        free << cluster if read(cluster).zero?
        break if free.size == count
      end
      raise Error, "no space on image" if free.size < count

      free.each_cons(2) { |a, b| write(a, b) }
      write(free.last, Layout::FAT_END)
      free
    end

    def free_chain(start_cluster)
      cluster = start_cluster
      seen = {}
      while valid?(cluster) && !seen[cluster]
        seen[cluster] = true
        next_cluster = read(cluster)
        write(cluster, 0)
        break unless continues?(next_cluster)
        cluster = next_cluster
      end
    end

    def chain(start_cluster, limit = nil)
      result = []
      cluster = start_cluster
      seen = {}
      while valid?(cluster)
        raise Error, "invalid FAT chain" if seen[cluster]
        seen[cluster] = true
        result << cluster
        break if limit && result.size >= limit
        next_cluster = read(cluster)
        break unless continues?(next_cluster)
        cluster = next_cluster
      end
      raise Error, "invalid FAT chain" if limit && result.size < limit
      result
    end

    def last(start_cluster)
      cluster = start_cluster
      seen = {}
      loop do
        raise Error, "invalid FAT chain" if seen[cluster]
        seen[cluster] = true
        next_cluster = read(cluster)
        return cluster unless continues?(next_cluster)
        cluster = next_cluster
      end
    end

    def sync
      size = Layout::FAT_SECTORS * Layout::SECTOR_SIZE
      @disk.copy(Layout::FAT1_START * Layout::SECTOR_SIZE,
                 Layout::FAT2_START * Layout::SECTOR_SIZE, size)
    end

    private

    def fat_offset(sector, cluster)
      sector * Layout::SECTOR_SIZE + cluster + cluster / 2
    end

    def continues?(value)
      value >= Layout::FIRST_CLUSTER && value <= Layout::FAT_CHAIN_MAX
    end
  end

  module FatTime
    module_function

    def encode(now = Time.now)
      year = now.year - 1980
      year = 0 if year < 0
      year = 127 if year > 127
      date = ((year & 0x7F) << 9) | ((now.month & 0x0F) << 5) | (now.day & 0x1F)
      time = ((now.hour & 0x1F) << 11) | ((now.min & 0x3F) << 5) | ((now.sec / 2) & 0x1F)
      [time, date]
    end
  end

  class NameCodec
    def initialize(msdos)
      @msdos = msdos
    end

    def msdos?
      @msdos
    end

    def encode(name)
      bytes = to_cp932(name)
      raise Error, "invalid filename" if bytes.empty?
      raise Error, "invalid filename" if bytes == ".".b || bytes == "..".b

      dot = bytes.rindex(".".b)
      if dot.nil?
        body = bytes
        ext = "".b
      elsif dot.zero?
        raise Error, "invalid filename"
      else
        body = bytes.byteslice(0, dot)
        ext = bytes.byteslice(dot + 1, bytes.bytesize - dot - 1) || "".b
      end
      raise Error, "invalid filename" if body.empty?
      validate(body)
      validate(ext)

      if @msdos
        body = upper(body)
        ext = upper(ext)
        raise Error, "filename too long" if body.bytesize > 8 || ext.bytesize > 3
        name8 = pad(body, 8, " ")
        ext3 = pad(ext, 3, " ")
        extarea = "\x00".b * 10
      else
        raise Error, "filename too long" if body.bytesize > 18 || ext.bytesize > 3
        name8 = pad(body, 8, " ")
        ext3 = pad(ext, 3, " ")
        rest = body.bytesize > 8 ? body.byteslice(8, 10) : "".b
        extarea = pad(rest, 10, "\x00")
      end

      { name8: name8, ext3: ext3, extarea: extarea }
    end

    def decode(raw)
      attr = raw.getbyte(11)
      name8 = raw.byteslice(0, 8).dup
      name8.setbyte(0, 0xE5) if name8.getbyte(0) == 0x05
      ext3 = raw.byteslice(8, 3)

      body = trim(name8)
      ext = trim(ext3)
      if !@msdos && name8.getbyte(7) != 0x20
        body += trim(raw.byteslice(12, 10))
      end

      name = ext.empty? ? body : body + ".".b + ext
      {
        name: name.b,
        attr: attr,
        cluster: raw.byteslice(26, 2).unpack1("v"),
        size: raw.byteslice(28, 4).unpack1("V"),
      }
    end

    def match?(name1, name2)
      fold(name1) == fold(name2)
    end

    def to_cp932(text)
      text.encode("CP932").b
    rescue Encoding::UndefinedConversionError, Encoding::InvalidByteSequenceError
      raise Error, "invalid filename encoding"
    end

    def dot_struct(name)
      {
        name8: pad(name.b, 8, " "),
        ext3: "   ".b,
        extarea: "\x00".b * 10,
      }
    end

    def build_entry(struct, attr, cluster, size)
      name8 = struct[:name8].b.dup
      name8.setbyte(0, 0x05) if name8.getbyte(0) == 0xE5
      entry = "\x00".b * Layout::ENTRY_SIZE
      entry[0, 8] = name8
      entry[8, 3] = struct[:ext3].b
      entry.setbyte(11, attr)
      entry[12, 10] = struct[:extarea].b
      time, date = FatTime.encode
      entry[22, 2] = [time].pack("v")
      entry[24, 2] = [date].pack("v")
      entry[26, 2] = [cluster].pack("v")
      entry[28, 4] = [size].pack("V")
      entry
    end

    private

    def pad(bytes, length, fill)
      bytes = bytes.b
      if bytes.bytesize >= length
        bytes.byteslice(0, length)
      else
        bytes + fill.b * (length - bytes.bytesize)
      end
    end

    def validate(bytes)
      bytes.each_byte do |b|
        if b < 0x20 || b == 0x7F || b == 0x20 || b == 0x2A || b == 0x3F
          raise Error, "invalid filename"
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

    def trim(bytes)
      string = bytes.b
      null = string.index("\x00".b)
      string = string.byteslice(0, null) if null
      trim_spaces(string)
    end

    def upper(bytes)
      map_ascii_case(bytes, true)
    end

    def fold(bytes)
      map_ascii_case(bytes, false)
    end

    def map_ascii_case(bytes, to_upper)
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
          if to_upper
            result << (byte >= 0x61 && byte <= 0x7A ? byte - 0x20 : byte)
          else
            result << (byte >= 0x41 && byte <= 0x5A ? byte + 0x20 : byte)
          end
          index += 1
        end
      end
      result.pack("C*")
    end
  end

  class DirEntry
    attr_reader :offset, :name, :attr, :cluster, :size

    def initialize(offset:, name:, attr:, cluster:, size:)
      @offset = offset
      @name = name
      @attr = attr
      @cluster = cluster
      @size = size
    end

    def directory?
      (@attr & 0x10) != 0
    end

    def volume?
      (@attr & 0x08) != 0
    end
  end

  class Directory
    def initialize(disk, fat, codec)
      @disk = disk
      @fat = fat
      @codec = codec
    end

    def each_slot(dir_cluster)
      if dir_cluster.zero?
        Layout::ROOT_ENTRIES.times do |index|
          offset = Layout::ROOT_START * Layout::SECTOR_SIZE + index * Layout::ENTRY_SIZE
          yield offset, @disk.bytes(offset, Layout::ENTRY_SIZE)
        end
      else
        cluster = dir_cluster
        seen = {}
        while @fat.valid?(cluster) && !seen[cluster]
          seen[cluster] = true
          base = cluster_offset(cluster)
          (Layout::SECTOR_SIZE / Layout::ENTRY_SIZE).times do |index|
            offset = base + index * Layout::ENTRY_SIZE
            yield offset, @disk.bytes(offset, Layout::ENTRY_SIZE)
          end
          next_cluster = @fat.read(cluster)
          break unless next_cluster >= Layout::FIRST_CLUSTER && next_cluster <= Layout::FAT_CHAIN_MAX
          cluster = next_cluster
        end
      end
    end

    def entries(dir_cluster)
      result = []
      each_slot(dir_cluster) do |offset, raw|
        first = raw.getbyte(0)
        break if first.zero?
        next if first == 0xE5
        result << decode(offset, raw)
      end
      result
    end

    def find(dir_cluster, name)
      target = @codec.to_cp932(name)
      matches = []
      each_slot(dir_cluster) do |offset, raw|
        first = raw.getbyte(0)
        break if first.zero?
        next if first == 0xE5
        entry = decode(offset, raw)
        next unless @codec.match?(entry.name, target)
        matches << entry
        break unless @codec.msdos?
      end
      return nil if matches.empty?
      raise Error, "ambiguous filename: #{name}" if matches.size > 1
      matches.first
    end

    def add(dir_cluster, struct, attr, cluster, size)
      each_slot(dir_cluster) do |offset, raw|
        first = raw.getbyte(0)
        if first.zero? || first == 0xE5
          @disk.write_bytes(offset, @codec.build_entry(struct, attr, cluster, size))
          return offset
        end
      end

      raise Error, "no space in root directory" if dir_cluster.zero?

      new_cluster = @fat.alloc(1).first
      @disk.write_bytes(cluster_offset(new_cluster), "\x00".b * Layout::SECTOR_SIZE)
      previous = @fat.last(dir_cluster)
      @fat.write(previous, new_cluster)
      @fat.write(new_cluster, Layout::FAT_END)
      offset = cluster_offset(new_cluster)
      @disk.write_bytes(offset, @codec.build_entry(struct, attr, cluster, size))
      offset
    end

    def update(offset, cluster, size)
      entry = @disk.bytes(offset, Layout::ENTRY_SIZE).dup
      time, date = FatTime.encode
      entry[22, 2] = [time].pack("v")
      entry[24, 2] = [date].pack("v")
      entry[26, 2] = [cluster].pack("v")
      entry[28, 4] = [size].pack("V")
      @disk.write_bytes(offset, entry)
    end

    def delete(offset)
      @disk.set_byte(offset, 0xE5)
    end

    def empty?(dir_cluster)
      each_slot(dir_cluster) do |offset, raw|
        first = raw.getbyte(0)
        break if first.zero?
        next if first == 0xE5
        child = decode(offset, raw)
        next if child.name == ".".b || child.name == "..".b
        return false
      end
      true
    end

    def cluster_offset(cluster)
      (Layout::DATA_START + cluster - 2) * Layout::SECTOR_SIZE
    end

    private

    def decode(offset, raw)
      info = @codec.decode(raw)
      DirEntry.new(offset: offset, name: info[:name], attr: info[:attr],
                   cluster: info[:cluster], size: info[:size])
    end
  end

  class FileSystem
    def initialize(disk, fat, directory, codec)
      @disk = disk
      @fat = fat
      @directory = directory
      @codec = codec
    end

    def transaction(&block)
      @disk.transaction(&block)
    end

    def flush
      @fat.sync
      @disk.save
    end

    def parse_path(path)
      raise Error, "invalid pathname" if path.nil? || path.empty?
      raise Error, "drive letter not supported" if path.include?(":")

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
      "/" + parse_path(path).join("/")
    end

    def list(path)
      cluster = resolve_dir(path || "/")
      @directory.entries(cluster).sort_by { |entry| entry.name }
    end

    def resolve_dir(path)
      resolve_dir_from_components(parse_path(path))
    end

    def resolve_dir_from_components(components)
      cluster = 0
      components.each do |component|
        entry = @directory.find(cluster, component)
        raise Error, "not found: #{component}" unless entry
        raise Error, "not a directory: #{component}" unless entry.directory?
        cluster = entry.cluster
      end
      cluster
    end

    def resolve_entry(path)
      components = parse_path(path)
      raise Error, "invalid pathname" if components.empty?
      parent = resolve_dir_from_components(components[0...-1])
      name = components.last
      entry = @directory.find(parent, name)
      raise Error, "not found: #{name}" unless entry
      [parent, entry]
    end

    def lookup_entry(path)
      components = parse_path(path)
      return nil if components.empty?
      parent = resolve_dir_from_components(components[0...-1])
      @directory.find(parent, components.last)
    end

    def read(entry)
      size = entry.size
      return "".b if size.zero?
      count = (size + Layout::SECTOR_SIZE - 1) / Layout::SECTOR_SIZE
      clusters = @fat.chain(entry.cluster, count)
      buffer = "".b
      clusters.each do |cluster|
        buffer << @disk.bytes(cluster_offset(cluster), Layout::SECTOR_SIZE)
      end
      buffer.byteslice(0, size)
    end

    def create_or_overwrite(parent_cluster, name, data)
      entry = @directory.find(parent_cluster, name)
      if entry
        raise Error, "cannot overwrite directory" if entry.directory?
        raise Error, "cannot overwrite volume label" if entry.volume?
        overwrite(entry, data)
      else
        create(parent_cluster, name, data)
      end
    end

    def create(parent_cluster, name, data)
      struct = @codec.encode(name)
      start_cluster, size = write_data(data)
      @directory.add(parent_cluster, struct, 0x20, start_cluster, size)
    end

    def overwrite(entry, data)
      old_cluster = entry.cluster
      start_cluster, size = write_data(data)
      @directory.update(entry.offset, start_cluster, size)
      @fat.free_chain(old_cluster)
    end

    def mkdir(path)
      components = parse_path(path)
      raise Error, "invalid pathname" if components.empty?
      name = components.pop
      parent = resolve_dir_from_components(components)
      raise Error, "file exists" if @directory.find(parent, name)

      struct = @codec.encode(name)
      cluster = @fat.alloc(1).first
      base = cluster_offset(cluster)
      @disk.write_bytes(base, "\x00".b * Layout::SECTOR_SIZE)
      @disk.write_bytes(base, @codec.build_entry(@codec.dot_struct("."), 0x10, cluster, 0))
      @disk.write_bytes(base + Layout::ENTRY_SIZE,
                        @codec.build_entry(@codec.dot_struct(".."), 0x10, parent, 0))
      @directory.add(parent, struct, 0x10, cluster, 0)
    end

    def rmdir(path)
      components = parse_path(path)
      raise Error, "cannot remove root directory" if components.empty?
      name = components.pop
      parent = resolve_dir_from_components(components)
      entry = @directory.find(parent, name)
      raise Error, "not found: #{name}" unless entry
      raise Error, "not a directory" unless entry.directory?
      raise Error, "directory not empty" unless @directory.empty?(entry.cluster)

      @fat.free_chain(entry.cluster)
      @directory.delete(entry.offset)
    end

    def rm(path)
      _parent, entry = resolve_entry(path)
      raise Error, "is a directory" if entry.directory?
      raise Error, "cannot remove volume label" if entry.volume?

      @fat.free_chain(entry.cluster)
      @directory.delete(entry.offset)
    end

    private

    def cluster_offset(cluster)
      (Layout::DATA_START + cluster - 2) * Layout::SECTOR_SIZE
    end

    def write_data(bytes)
      bytes = bytes.b
      count = (bytes.bytesize + Layout::SECTOR_SIZE - 1) / Layout::SECTOR_SIZE
      clusters = @fat.alloc(count)
      clusters.each_with_index do |cluster, index|
        chunk = bytes.byteslice(index * Layout::SECTOR_SIZE, Layout::SECTOR_SIZE) || "".b
        buffer = "\x00".b * Layout::SECTOR_SIZE
        buffer[0, chunk.bytesize] = chunk
        @disk.write_bytes(cluster_offset(cluster), buffer)
      end
      [clusters.first || 0, bytes.bytesize]
    end
  end

  module HostFS
    module_function

    def read(path)
      File.binread(path)
    rescue SystemCallError => e
      raise Error, "cannot open file: #{e.message}"
    end

    def write(path, data)
      File.binwrite(path, data)
    rescue SystemCallError => e
      raise Error, "cannot write file: #{e.message}"
    end

    def basename(path)
      parts = path.split(%r{[/\\]+}).reject(&:empty?)
      raise Error, "invalid file name" if parts.empty?
      parts.last
    end

    def name(bytes)
      string = bytes.dup.force_encoding("CP932")
      return string.encode("UTF-8") if string.valid_encoding?
      bytes
    end
  end

  module Commands
    class Base
      def initialize(fs, out = $stdout)
        @fs = fs
        @out = out
      end
    end

    class Ls < Base
      def call(path = nil)
        path ||= "/"
        entries = @fs.list(path)
        @out.binmode
        @out.write("Directory of #{@fs.display_path(path)}\n\n")
        entries.each do |entry|
          if entry.directory?
            @out.write("<DIR>".ljust(15))
          elsif entry.volume?
            @out.write("<VOL>".ljust(15))
          else
            @out.write(entry.size.to_s.rjust(14))
            @out.write(" ")
          end
          @out.write(entry.name)
          @out.write("\n")
        end
      end
    end

    class Put < Base
      def call(file, image_path = nil)
        data = HostFS.read(file)
        host_base = HostFS.basename(file)

        if image_path.nil?
          @fs.create_or_overwrite(0, host_base, data)
        elsif image_path.end_with?("/") || image_path.end_with?("\\")
          parent = @fs.resolve_dir(image_path)
          @fs.create_or_overwrite(parent, host_base, data)
        else
          entry = @fs.lookup_entry(image_path)
          if entry
            if entry.directory?
              @fs.create_or_overwrite(entry.cluster, host_base, data)
            elsif entry.volume?
              raise Error, "cannot overwrite volume label"
            else
              @fs.overwrite(entry, data)
            end
          else
            components = @fs.parse_path(image_path)
            name = components.pop
            parent = @fs.resolve_dir_from_components(components)
            @fs.create_or_overwrite(parent, name, data)
          end
        end
      end
    end

    class Get < Base
      def call(path, dest = nil)
        _parent, entry = @fs.resolve_entry(path)
        raise Error, "is a directory" if entry.directory?
        raise Error, "cannot get volume label" if entry.volume?

        data = @fs.read(entry)
        stored = HostFS.name(entry.name)
        if dest.nil?
          dest = stored
        elsif File.directory?(dest)
          dest = File.join(dest, stored)
        end
        HostFS.write(dest, data)
      end
    end

    class Cat < Base
      def call(*paths)
        buffers = paths.map do |path|
          _parent, entry = @fs.resolve_entry(path)
          raise Error, "is a directory: #{path}" if entry.directory?
          raise Error, "cannot read volume label: #{path}" if entry.volume?
          @fs.read(entry)
        end

        @out.binmode
        @out.write(buffers.join)
      end
    end

    class Mkdir < Base
      def call(path)
        @fs.mkdir(path)
      end
    end

    class Rmdir < Base
      def call(path)
        @fs.rmdir(path)
      end
    end

    class Rm < Base
      def call(path)
        @fs.rm(path)
      end
    end

    class Runner
      COMMANDS = {
        "ls"    => { klass: Ls,    min: 0, max: 1,    write: false, per_arg: false },
        "put"   => { klass: Put,   min: 1, max: 2,    write: true,  per_arg: false },
        "get"   => { klass: Get,   min: 1, max: 2,    write: false, per_arg: false },
        "cat"   => { klass: Cat,   min: 1, max: nil,  write: false, per_arg: false },
        "mkdir" => { klass: Mkdir, min: 1, max: nil,  write: true,  per_arg: true },
        "rmdir" => { klass: Rmdir, min: 1, max: nil,  write: true,  per_arg: true },
        "rm"    => { klass: Rm,    min: 1, max: nil,  write: true,  per_arg: true },
      }.freeze

      def initialize(fs, out = $stdout)
        @fs = fs
        @out = out
      end

      def run(command, args)
        spec = COMMANDS[command]
        raise UsageError unless spec
        raise UsageError if args.size < spec[:min]
        raise UsageError if spec[:max] && args.size > spec[:max]

        command_object = spec[:klass].new(@fs, @out)
        unless spec[:write]
          command_object.call(*args)
          return
        end

        if spec[:per_arg]
          args.each do |arg|
            @fs.transaction { command_object.call(arg) }
            @fs.flush
          end
        else
          @fs.transaction { command_object.call(*args) }
          @fs.flush
        end
      end
    end
  end

  class CLI
    USAGE = "usage: ruby HuDiskImage.rb [--msdos] IMAGE COMMAND [ARGS...]"

    def self.run(argv)
      new(argv).run
    end

    def initialize(argv)
      @argv = argv.dup
    end

    def run
      msdos = false
      if @argv.first == "--msdos"
        msdos = true
        @argv.shift
      elsif @argv.first&.start_with?("--")
        raise UsageError
      end

      raise UsageError if @argv.size < 2
      image = @argv.shift
      command = @argv.shift
      args = @argv

      disk = DiskImage.new(image)
      fat = Fat12.new(disk)
      codec = NameCodec.new(msdos)
      directory = Directory.new(disk, fat, codec)
      fs = FileSystem.new(disk, fat, directory, codec)
      Commands::Runner.new(fs).run(command, args)
      0
    rescue UsageError
      warn USAGE
      2
    rescue Error => e
      warn "HuDiskImage: #{e.message}"
      1
    end
  end
end

if __FILE__ == $PROGRAM_NAME
  exit HuDiskImage::CLI.run(ARGV)
end
