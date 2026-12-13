#!/usr/bin/env ruby
#
# x68k_parted.rb
#
# Human68k SASIイメージのパーティションテーブルを表示・編集する。
# --create SIZE IMAGE を指定すると、未存在のIMAGEを空の状態で作成する。
# SIZEは10MB、20MB、40MBのいずれか。作成したイメージにはIPLを書き込まない。
#
# This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
# このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
#
# 2026-12-14 programed by Meister with AIs
#

require 'pp'

RECORD_SIZE = 256
PARTITION_TABLE_OFFSET = 1024
PARTITION_TABLE_SIZE = 256
PARTITION_COUNT = 15
# Human68k SASIの256バイトレコード数。10MBは同梱の実イメージに合わせる。
CREATE_IMAGE_RECORDS = {
    10 => 40_788,
    20 => 81_576,
    40 => 0x27930,
}.freeze

def print_help_message()
    puts <<~EOD
        Usage:
          #{$PROGRAM_NAME} [--create SIZE] HDD_IMAGE [IPL_OR_KERNEL_FILE]

        --create SIZE creates a new image (10MB, 20MB, or 40MB).
        Existing files are never overwritten.

        Help:

          Human68k
           b   toggle a bootable flag
           e   toggle a enable flag

          Generic
           d   delete a partition
           F   list free unpartitioned space
           n   add a new partition
           p   print the partition table
           t   change a partition label

          Misc
           m   print this menu

          Save & Exit
           w   write table to disk and exit
           q   quit without saving changes

          Initialize a new partition table
           o   initialize an empty Human68k partition table in memory

          Other
           ipl write IPL 2nd stage
    EOD

end


def gets_partition_number()
    print('Partition number (1-15): ')
    line = $stdin.gets
    return nil unless line
    idx = line.chomp
    return nil if idx !~ /^[0-9]+$/
    idx = idx.to_i
    return idx if (0 < idx) && (idx <= 15)
    return nil
end

def free_partition_extents(parttab, record_count)
    # Human68kの一般的な配置に合わせ、先頭33レコードと末尾5レコードを予約する。
    first_record = 33
    last_record = record_count - 5
    occupied = parttab.each_with_object([]) do |item, ranges|
        next if item[:start] == 0 && item[:size] == 0
        raise ArgumentError, 'partition table contains an incomplete partition entry' if item[:start] == 0 || item[:size] == 0

        finish = item[:start] + item[:size]
        if item[:start] < 5 || finish < item[:start] || finish > record_count
            raise ArgumentError, 'partition table contains an out-of-range partition'
        end
        ranges << [item[:start], finish]
    end.sort_by(&:first)

    occupied.each_cons(2) do |left, right|
        raise ArgumentError, 'partition table contains overlapping partitions' if right[0] < left[1]
    end

    extents = []
    cursor = first_record
    occupied.each do |start, finish|
        next if finish <= cursor
        break if start >= last_record

        if start > cursor
            extents << [cursor, [start, last_record].min - cursor]
        end
        cursor = [cursor, finish].max
        break if cursor >= last_record
    end
    extents << [cursor, last_record - cursor] if cursor < last_record
    extents
end

def read_positive_integer(prompt)
    print(prompt)
    line = $stdin.gets
    return nil unless line
    return nil unless line.chomp.match?(/\A[0-9]+\z/)

    value = line.to_i
    value if value > 0
end

def add_partition(parttab, record_count)
    idx = gets_partition_number()
    return unless idx

    entry = parttab[idx - 1]
    unless entry[:start] == 0 && entry[:size] == 0
        puts("Partition #{idx} is already allocated.")
        return
    end

    print('Partition label (up to 8 bytes) [Human68k]: ')
    label_input = $stdin.gets
    return unless label_input
    label = label_input.chomp
    label = 'Human68k' if label.empty?
    if label.bytesize > 8 || label.include?("\0")
        puts('Partition label must be 1 to 8 bytes.')
        return
    end

    begin
        extents = free_partition_extents(parttab, record_count)
    rescue ArgumentError => error
        puts(error.message)
        return
    end
    if extents.empty?
        puts('No free partition space is available.')
        return
    end

    puts('Free extents (start record, record count):')
    extents.each { |start, count| puts("  #{start}, #{count}") }
    size = read_positive_integer('Partition size in records: ')
    return unless size

    extent = extents.find { |_start, count| count >= size }
    unless extent
        puts('No free extent is large enough for that partition.')
        return
    end

    entry[:label] = label.b.ljust(8, "\0".b)
    entry[:flag] = 2
    entry[:start] = extent[0]
    entry[:size] = size
    puts("Partition #{idx} allocated: start=#{entry[:start]}, records=#{entry[:size]}, label=#{label}.")
    puts('The partition table is changed in memory. Use w to save it.')
end

def empty_human68k_partition_table(record_count)
    # xdf2hdf.cと同じディスク情報を作り、15個のパーティションを未割当状態にする。
    diskinfo = {
        mark: 'X68K'.b,
        max_record: record_count,
        backup_truck: record_count,
        shipping_truck: 0xAF50,
    }
    parttab = Array.new(PARTITION_COUNT) {
        {
            label: "\0".b * 8,
            flag: 0,
            start: 0,
            size: 0,
        }
    }
    [diskinfo, parttab]
end

def serialize_partition_table(diskinfo, parttab)
    header = [
        diskinfo[:mark],
        [diskinfo[:max_record]].pack('N'),
        [diskinfo[:backup_truck]].pack('N'),
        [diskinfo[:shipping_truck]].pack('N'),
    ].join
    entries = parttab.map do |item|
        [
            (item[:label] + ("\0".b * 8))[0..7],
            [item[:flag]].pack('C') + [item[:start]].pack('N')[1..3],
            [item[:size]].pack('N'),
        ].join
    end.join
    header + entries
end

def create_hdd_image(path, size_mb)
    record_count = CREATE_IMAGE_RECORDS.fetch(size_mb)
    image_size = record_count * RECORD_SIZE
    diskinfo, parttab = empty_human68k_partition_table(record_count)
    created = false

    begin
        File.open(path, File::WRONLY | File::CREAT | File::EXCL, 0o666) do |image|
            created = true
            zero_block = "\0".b * 65_536
            remaining = image_size
            while remaining > 0
                length = [remaining, zero_block.bytesize].min
                written = image.write(zero_block.byteslice(0, length))
                raise IOError, 'cannot initialize HDD image' unless written == length

                remaining -= written
            end
            image.seek(PARTITION_TABLE_OFFSET)
            table = serialize_partition_table(diskinfo, parttab)
            raise IOError, 'cannot write Human68k partition table' unless image.write(table) == table.bytesize
        end
    rescue Errno::EEXIST
        raise ArgumentError, "refusing to overwrite existing file: #{path}"
    rescue StandardError
        File.delete(path) if created && File.exist?(path)
        raise
    end

    puts("Created #{path}: #{size_mb} MB (#{image_size} bytes, #{record_count} records).")
end


arguments = ARGV.dup
create_size_mb = nil
if arguments.first == '--create'
    unless arguments.length >= 3
        abort("usage: #{$PROGRAM_NAME} [--create SIZE_MB] HDD_IMAGE [IPL_OR_KERNEL_FILE]")
    end
    size_match = /\A([0-9]+)MB\z/i.match(arguments[1])
    unless size_match
        abort("invalid capacity: #{arguments[1]} (use 10MB, 20MB, or 40MB)")
    end
    create_size_mb = size_match[1].to_i
    unless CREATE_IMAGE_RECORDS.key?(create_size_mb)
        abort('capacity must be 10MB, 20MB, or 40MB')
    end
    arguments.shift(2)
end

unless (1..2).cover?(arguments.length)
    abort("usage: #{$PROGRAM_NAME} [--create SIZE_MB] HDD_IMAGE [IPL_OR_KERNEL_FILE]")
end

imgname = arguments[0]
source_path = arguments[1]
create_hdd_image(imgname, create_size_mb) if create_size_mb

fs = File.open(imgname, "rb+")

imgsize = fs.stat.size
if imgsize < PARTITION_TABLE_OFFSET + PARTITION_TABLE_SIZE
    abort("HDD image is too small to contain a Human68k partition table.")
end
if (imgsize % RECORD_SIZE) != 0
    abort("HDD image size must be a multiple of #{RECORD_SIZE} bytes.")
end
record_count = imgsize / RECORD_SIZE
if record_count > 0xFFFF_FFFF
    abort("HDD image record count does not fit the Human68k disk information field.")
end

fs.seek(0)
ipl_1st = fs.read(1024)
buff = fs.read(256).bytes.each_slice(16).map{|data|
    data.pack('C*')
}
p diskinfo = {
    mark:           buff.first[ 0..3 ],
    max_record:     buff.first[ 4..7 ].unpack1('N'),
    backup_truck:   buff.first[ 8..11].unpack1('N'),
    shipping_truck: buff.first[12..15].unpack1('N'),
}
parttab = buff[1..-1].map{|data|
    {
        label: data[0..7],
        flag:  data[8].unpack1('C'),
        start: ("\x00" + data[ 9..11]).unpack1('N'),
        size:  data[12..15].unpack1('N'),
    }
}


while true
    print 'Command (m for help): '
    line = $stdin.gets
    break unless line
    cmd = line.chomp

    case cmd
    when 'm'
        print_help_message()
    when 'p'
        puts("Disk image #{imgname}: #{imgsize / 1024 / 1024}, #{imgsize} bytes, #{imgsize / 256} sectors")
        puts("No.\tFlag\tStart\tSectors\tSize\tLabel")
        parttab.each_with_index {|item, i|
            if item[:start] != 0
                flag = 'En'
                if item[:flag] == 0
                    flag = 'Boot'
                elsif (item[:flag] & 1) != 0
                    flag = 'Dis'
                end
                puts("#{i + 1}\t#{flag}\t#{item[:start]}\t#{item[:size]}\t#{item[:size] * 256}\t#{item[:label]}")
            end
        }
    when 'n'
        add_partition(parttab, record_count)
    when 'b'
        if idx = gets_partition_number()
            if parttab[idx - 1][:flag] == 0
                parttab[idx - 1][:flag] = 2
                puts("Partition #{idx} changed to enable.")
            elsif (parttab[idx - 1][:flag] & 1) == 0
                parttab[idx - 1][:flag] = 0
                puts("Partition #{idx} changed to bootable.")
                (1..15).each{|i|
                    if (i != idx) && (parttab[i - 1][:start] != 0) && (parttab[i - 1][:flag] == 0)
                        parttab[i - 1][:flag] = 2
                        puts("Partition #{i} changed to enable.")
                    end
                }
            end
        end
    when 'e'
        if idx = gets_partition_number()
            if (parttab[idx - 1][:flag] & 1) != 0
                parttab[idx - 1][:flag] = 2
                puts("Partition #{idx} changed to enable.")
            else
                parttab[idx - 1][:flag] = 1
                puts("Partition #{idx} changed to disable.")
            end
        end
    when 't'
        if idx = gets_partition_number()
            label = $stdin.gets.chomp
            parttab[idx -1][:label] = (label + "\0" * 8)[0..7]
        end
    when 'o'
        diskinfo, parttab = empty_human68k_partition_table(record_count)
        puts('An empty Human68k partition table is ready. Use w to save it.')
    when 'w'
        buff = serialize_partition_table(diskinfo, parttab)
        fs.seek(PARTITION_TABLE_OFFSET)
        fs.write(buff)
        puts('The partition table has been altered.')
        fs.close
        exit
    when 'q'
        fs.close
        exit
    when 'ipl'
        unless source_path
            puts('Specify an IPL file as the second argument.')
            next
        end
        z_file = open(source_path, 'rb').read
        mark = z_file[0..1]
        addr = z_file[22..25]
        if (mark == "\x60\x1a") && (addr == "\x00\x00\x24\x00")
            ipl_data = z_file[28..-1]
            fill = "\x00" * (1024 - ipl_data.size)
            ipl_data = ipl_data + fill
            if idx = gets_partition_number()
                p start_sector = parttab[idx - 1][:start]
                fs.seek(start_sector * 256)
                fs.write(ipl_data)
                puts("IPL 2nd stage at sector #{start_sector} has been altered.")
                fs.close
                exit
            end
        end
    when 'kernel'
        unless source_path
            puts('Specify a kernel file as the second argument.')
            next
        end
        z_file = open(source_path, 'rb').read
        mark = z_file[0..1]
        if mark == "\x60\x1a"
            fill = "\x00" * (512 - (z_file.size % 512))
            image = z_file + fill
            if idx = gets_partition_number()
                p start_sector = parttab[idx - 1][:start] + 4
                fs.seek(start_sector * 256)
                fs.write(image)
                puts("Kernel image at sector #{start_sector} size #{image.size / 256} sectors has been altered.")
                fs.close
                exit
            end
        else
            puts('Invalid IPL file.')
        end
    end

end


