#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>

#include "layout.hpp"
#include "types.hpp"

namespace hudisk {

enum class Mode { Human68k, MsDos };

struct NameStruct {
  std::array<u8, 8> name8{};
  std::array<u8, 3> ext3{};
  std::array<u8, 10> extarea{};
};

struct EntryInfo {
  std::string name;
  u8 attr = 0;
  u16 cluster = 0;
  u32 size = 0;
};

class NameCodec {
 public:
  explicit NameCodec(Mode mode);

  bool msdos() const { return mode_ == Mode::MsDos; }

  NameStruct encode(std::string_view utf8_name) const;
  EntryInfo decode(std::span<const u8> raw) const;

  bool match(std::string_view first, std::string_view second) const;
  std::string to_cp932(std::string_view utf8) const;

  NameStruct dot_struct(std::string_view name) const;
  std::array<u8, layout::ENTRY_SIZE> build_entry(const NameStruct& structure,
                                                 u8 attr, u16 cluster,
                                                 u32 size) const;

 private:
  static void validate(std::string_view bytes);
  static std::string trim_spaces(std::string_view bytes);
  static std::string trim(std::string_view bytes);
  static std::string upper(std::string_view bytes);
  static std::string fold(std::string_view bytes);
  static std::string map_ascii_case(std::string_view bytes, bool to_upper);
  static void fill_array(std::span<u8> out, std::string_view bytes, u8 fill);

  Mode mode_;
};

}  // namespace hudisk
