//
// HuDiskImage.cpp
//
// Human68kのFDイメージファイル/HDDイメージファイルを操作するコマンドラインツール
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#define UNLZH_VERSION "0.9"

#include <string>
#include <vector>

#include "cli.hpp"
#include "encoding.hpp"

int main(int argc, char** argv) {
  // CLI本体へ処理を渡す前に、Windowsの標準出力をバイナリモードにする。
  hudisk::encoding::set_stdout_binary();

#ifdef _WIN32
  (void)argc;
  (void)argv;
  return hudisk::cli::run(hudisk::encoding::command_line_arguments());
#else
  std::vector<std::string> arguments;
  arguments.reserve(argc > 0 ? static_cast<std::size_t>(argc - 1) : 0);
  for (int index = 1; index < argc; ++index) {
    arguments.emplace_back(argv[index]);
  }
  return hudisk::cli::run(arguments);
#endif
}
