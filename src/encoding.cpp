//
// HuDiskImage - encoding.cpp
//
// Windowsとiconv環境の文字コード変換、およびUTF-8パス処理を提供する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#include "encoding.hpp"

#include <cerrno>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "error.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <shellapi.h>
#include <windows.h>
#else
#include <iconv.h>
#endif

namespace hudisk::encoding {

#ifdef _WIN32

namespace {

// Windows APIのUTF-8変換を共通化し、ファイルパスと名前変換で再利用する。
std::wstring wide_from_utf8(std::string_view utf8) {
  if (utf8.empty()) {
    return {};
  }
  const int length = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
      static_cast<int>(utf8.size()), nullptr, 0);
  if (length <= 0) {
    throw Error("invalid filename encoding");
  }
  std::wstring result(static_cast<std::size_t>(length), L'\0');
  const int written = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
      static_cast<int>(utf8.size()), result.data(), length);
  if (written <= 0) {
    throw Error("invalid filename encoding");
  }
  return result;
}

std::string utf8_from_wide_internal(std::wstring_view wide) {
  if (wide.empty()) {
    return {};
  }
  const int length = WideCharToMultiByte(
      CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
      nullptr, 0, nullptr, nullptr);
  if (length <= 0) {
    throw Error("invalid filename encoding");
  }
  std::string result(static_cast<std::size_t>(length), '\0');
  const int written = WideCharToMultiByte(
      CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
      result.data(), length, nullptr, nullptr);
  if (written <= 0) {
    throw Error("invalid filename encoding");
  }
  return result;
}

}  // namespace

std::string utf8_from_wide(std::wstring_view wide) {
  return utf8_from_wide_internal(wide);
}

std::string cp932_from_utf8(std::string_view utf8) {
  // 置換文字を許さず、CP932で表現できない入力名はエラーにする。
  const std::wstring wide = wide_from_utf8(utf8);
  if (wide.empty()) {
    return {};
  }

  BOOL used_default = FALSE;
  int length = WideCharToMultiByte(
      932, WC_NO_BEST_FIT_CHARS, wide.data(), static_cast<int>(wide.size()),
      nullptr, 0, nullptr, &used_default);
  if (length <= 0 || used_default) {
    throw Error("invalid filename encoding");
  }

  std::string result(static_cast<std::size_t>(length), '\0');
  used_default = FALSE;
  const int written = WideCharToMultiByte(
      932, WC_NO_BEST_FIT_CHARS, wide.data(), static_cast<int>(wide.size()),
      result.data(), length, nullptr, &used_default);
  if (written <= 0 || used_default) {
    throw Error("invalid filename encoding");
  }
  return result;
}

std::string utf8_from_cp932(std::string_view cp932) {
  // ディスク内のCP932バイト列をUTF-8へ変換する。
  if (cp932.empty()) {
    return {};
  }
  const int length = MultiByteToWideChar(
      932, MB_ERR_INVALID_CHARS, cp932.data(),
      static_cast<int>(cp932.size()), nullptr, 0);
  if (length <= 0) {
    throw Error("invalid filename encoding");
  }
  std::wstring wide(static_cast<std::size_t>(length), L'\0');
  const int written = MultiByteToWideChar(
      932, MB_ERR_INVALID_CHARS, cp932.data(),
      static_cast<int>(cp932.size()), wide.data(), length);
  if (written <= 0) {
    throw Error("invalid filename encoding");
  }
  return utf8_from_wide_internal(wide);
}

std::filesystem::path path_from_utf8(std::string_view utf8) {
  return std::filesystem::path(wide_from_utf8(utf8));
}

void set_stdout_binary() {
  _setmode(_fileno(stdout), _O_BINARY);
}

std::vector<std::string> command_line_arguments() {
  // Windowsのワイド文字引数をUTF-8にして、他の処理系と同じ表現にそろえる。
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv == nullptr) {
    throw Error("cannot read command line");
  }
  std::vector<std::string> arguments;
  arguments.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
  for (int index = 1; index < argc; ++index) {
    arguments.push_back(utf8_from_wide_internal(argv[index]));
  }
  LocalFree(argv);
  return arguments;
}

#else

namespace {

std::string convert_iconv(const char* from, const char* to,
                          std::string_view input) {
  // iconvが出力バッファ不足を返した場合は、必要容量を増やして変換を続ける。
  iconv_t converter = iconv_open(to, from);
  if (converter == reinterpret_cast<iconv_t>(-1)) {
    throw Error("invalid filename encoding");
  }

  std::string output;
  char buffer[4096];
  char* input_pointer = const_cast<char*>(input.data());
  std::size_t input_left = input.size();

  while (input_left > 0) {
    char* output_pointer = buffer;
    std::size_t output_left = sizeof(buffer);
    const std::size_t result = iconv(converter, &input_pointer, &input_left,
                                     &output_pointer, &output_left);
    output.append(buffer, sizeof(buffer) - output_left);
    if (result == static_cast<std::size_t>(-1)) {
      if (errno == E2BIG) {
        continue;
      }
      iconv_close(converter);
      throw Error("invalid filename encoding");
    }
  }

  iconv_close(converter);
  return output;
}

}  // namespace

std::string cp932_from_utf8(std::string_view utf8) {
  return convert_iconv("UTF-8", "CP932", utf8);
}

std::string utf8_from_cp932(std::string_view cp932) {
  return convert_iconv("CP932", "UTF-8", cp932);
}

std::filesystem::path path_from_utf8(std::string_view utf8) {
  return std::filesystem::path(std::string(utf8));
}

void set_stdout_binary() {}

#endif

}  // namespace hudisk::encoding
