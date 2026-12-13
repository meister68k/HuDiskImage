//
// HuDiskImage - name_codec.cpp
//
// Human68k 18.3名とMS-DOS 8.3名をCP932のディレクトリエントリへ変換する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "name_codec.hpp"

#include <algorithm>
#include <array>
#include <string>

#include "encoding.hpp"
#include "error.hpp"
#include "fat_time.hpp"

namespace hudisk {

namespace {

// ディレクトリエントリの日時、クラスタ番号、ファイルサイズをLEで格納する。
void put_u16(std::array<u8, layout::ENTRY_SIZE>& entry, usize offset, u16 value) {
  entry[offset] = static_cast<u8>(value & 0xFF);
  entry[offset + 1] = static_cast<u8>((value >> 8) & 0xFF);
}

void put_u32(std::array<u8, layout::ENTRY_SIZE>& entry, usize offset, u32 value) {
  entry[offset] = static_cast<u8>(value & 0xFF);
  entry[offset + 1] = static_cast<u8>((value >> 8) & 0xFF);
  entry[offset + 2] = static_cast<u8>((value >> 16) & 0xFF);
  entry[offset + 3] = static_cast<u8>((value >> 24) & 0xFF);
}

}  // namespace

NameCodec::NameCodec(Mode mode) : mode_(mode) {}

std::string NameCodec::to_cp932(std::string_view utf8) const {
  return encoding::cp932_from_utf8(utf8);
}

void NameCodec::fill_array(std::span<u8> out, std::string_view bytes, u8 fill) {
  std::fill(out.begin(), out.end(), fill);
  const usize count = std::min(out.size(), bytes.size());
  for (usize index = 0; index < count; ++index) {
    out[index] = static_cast<u8>(bytes[index]);
  }
}

void NameCodec::validate(std::string_view bytes) {
  for (char character : bytes) {
    const u8 byte = static_cast<u8>(character);
    if (byte < 0x20 || byte == 0x7F || byte == 0x20 || byte == '*' || byte == '?') {
      throw Error("invalid filename");
    }
  }
}

std::string NameCodec::trim_spaces(std::string_view bytes) {
  std::string result(bytes);
  while (!result.empty() && static_cast<u8>(result.back()) == 0x20) {
    result.pop_back();
  }
  return result;
}

std::string NameCodec::trim(std::string_view bytes) {
  std::string result(bytes);
  const usize null_position = result.find('\0');
  if (null_position != std::string::npos) {
    result.resize(null_position);
  }
  return trim_spaces(result);
}

std::string NameCodec::map_ascii_case(std::string_view bytes, bool to_upper) {
  std::string result;
  result.reserve(bytes.size());
  usize index = 0;
  while (index < bytes.size()) {
    const u8 byte = static_cast<u8>(bytes[index]);
    if ((byte >= 0x81 && byte <= 0x9F) || (byte >= 0xE0 && byte <= 0xFC)) {
      result.push_back(static_cast<char>(byte));
      if (index + 1 < bytes.size()) {
        result.push_back(bytes[index + 1]);
        index += 2;
      } else {
        ++index;
      }
    } else {
      if (to_upper) {
        result.push_back(static_cast<char>(byte >= 0x61 && byte <= 0x7A ? byte - 0x20 : byte));
      } else {
        result.push_back(static_cast<char>(byte >= 0x41 && byte <= 0x5A ? byte + 0x20 : byte));
      }
      ++index;
    }
  }
  return result;
}

std::string NameCodec::upper(std::string_view bytes) {
  return map_ascii_case(bytes, true);
}

std::string NameCodec::fold(std::string_view bytes) {
  return map_ascii_case(bytes, false);
}

NameStruct NameCodec::encode(std::string_view utf8_name) const {
  // UTF-8名をCP932へ変換後、モードごとの長さと禁止文字を検査して格納領域へ分ける。
  const std::string bytes = to_cp932(utf8_name);
  if (bytes.empty() || bytes == "." || bytes == "..") {
    throw Error("invalid filename");
  }

  const usize dot = bytes.rfind('.');
  std::string body;
  std::string extension;
  if (dot == std::string::npos) {
    body = bytes;
  } else if (dot == 0) {
    throw Error("invalid filename");
  } else {
    body = bytes.substr(0, dot);
    extension = bytes.substr(dot + 1);
  }
  if (body.empty()) {
    throw Error("invalid filename");
  }
  validate(body);
  validate(extension);

  NameStruct structure;
  if (msdos()) {
    body = upper(body);
    extension = upper(extension);
    if (body.size() > 8 || extension.size() > 3) {
      throw Error("filename too long");
    }
    fill_array(structure.name8, body, 0x20);
    fill_array(structure.ext3, extension, 0x20);
    structure.extarea.fill(0x00);
  } else {
    if (body.size() > 18 || extension.size() > 3) {
      throw Error("filename too long");
    }
    fill_array(structure.name8, body, 0x20);
    fill_array(structure.ext3, extension, 0x20);
    const std::string rest = body.size() > 8 ? body.substr(8, 10) : std::string();
    fill_array(structure.extarea, rest, 0x00);
  }
  return structure;
}

EntryInfo NameCodec::decode(std::span<const u8> raw) const {
  // 8.3名またはHuman68k拡張名を組み立て、共通の属性・サイズ情報も取り出す。
  const u8 attr = raw[11];
  std::string name8(reinterpret_cast<const char*>(raw.data()), 8);
  if (static_cast<u8>(name8[0]) == 0x05) {
    name8[0] = static_cast<char>(0xE5);
  }
  const std::string ext3(reinterpret_cast<const char*>(raw.data() + 8), 3);

  std::string body = trim(name8);
  const std::string extension = trim(ext3);
  if (!msdos() && static_cast<u8>(name8[7]) != 0x20) {
    const std::string extra(reinterpret_cast<const char*>(raw.data() + 12), 10);
    body += trim(extra);
  }

  EntryInfo info;
  info.name = extension.empty() ? body : body + "." + extension;
  info.attr = attr;
  info.timestamp.time = static_cast<u16>(raw[22] |
      (static_cast<u16>(raw[23]) << 8));
  info.timestamp.date = static_cast<u16>(raw[24] |
      (static_cast<u16>(raw[25]) << 8));
  info.cluster = static_cast<u16>(static_cast<u16>(raw[26]) |
                                  (static_cast<u16>(raw[27]) << 8));
  info.size = static_cast<u32>(raw[28]) |
              (static_cast<u32>(raw[29]) << 8) |
              (static_cast<u32>(raw[30]) << 16) |
              (static_cast<u32>(raw[31]) << 24);
  return info;
}

bool NameCodec::match(std::string_view first, std::string_view second) const {
  return fold(first) == fold(second);
}

NameStruct NameCodec::dot_struct(std::string_view name) const {
  NameStruct structure;
  fill_array(structure.name8, name, 0x20);
  structure.ext3.fill(0x20);
  structure.extarea.fill(0x00);
  return structure;
}

std::array<u8, layout::ENTRY_SIZE> NameCodec::build_entry(
    const NameStruct& structure, u8 attr, u16 cluster, u32 size,
    std::optional<FatTimestamp> timestamp) const {
  // 名前領域と標準ディレクトリエントリ項目を一つの32バイト列に組み立てる。
  std::array<u8, layout::ENTRY_SIZE> entry{};
  std::copy(structure.name8.begin(), structure.name8.end(), entry.begin());
  if (entry[0] == 0xE5) {
    entry[0] = 0x05;
  }
  std::copy(structure.ext3.begin(), structure.ext3.end(), entry.begin() + 8);
  entry[11] = attr;
  std::copy(structure.extarea.begin(), structure.extarea.end(), entry.begin() + 12);

  const FatTimestamp stored_timestamp = timestamp.value_or(fat_time_encode_now());
  put_u16(entry, 22, stored_timestamp.time);
  put_u16(entry, 24, stored_timestamp.date);
  put_u16(entry, 26, cluster);
  put_u32(entry, 28, size);
  return entry;
}

}  // namespace hudisk
