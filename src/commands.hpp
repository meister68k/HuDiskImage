//
// HuDiskImage - commands.hpp
//
// ls/put/get/cat/mkdir/rmdir/rmの処理と、コマンド実行管理を実装する。
//
// This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
// このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。
//
// 2026-12-14 programed by Meister with AIs
//

#pragma once

#include <iostream>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include "types.hpp"

namespace hudisk {

class FileSystem;

namespace commands {

// 各サブコマンドが共有するファイルシステムと出力先。
class Command {
 public:
  virtual ~Command() = default;
  virtual void execute(const std::vector<std::string>& args) = 0;

 protected:
  Command(FileSystem& fs, std::ostream& out) : fs_(fs), out_(out) {}

  FileSystem& fs_;
  std::ostream& out_;
};

// ディレクトリ一覧の表示。
class Ls : public Command {
 public:
  Ls(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// ホストからイメージへのファイル格納。
class Put : public Command {
 public:
  Put(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// イメージからホストへのファイル取出し。
class Get : public Command {
 public:
  Get(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// イメージ内ファイルの標準出力への連結。
class Cat : public Command {
 public:
  Cat(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// イメージ内ディレクトリの作成。
class Mkdir : public Command {
 public:
  Mkdir(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// 空ディレクトリの削除。
class Rmdir : public Command {
 public:
  Rmdir(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// 通常ファイルの削除。
class Rm : public Command {
 public:
  Rm(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

// コマンド名から実装を選び、引数検査と変更処理のトランザクションを管理する。
class Runner {
 public:
  Runner(FileSystem& fs, std::ostream& out = std::cout);

  void run(const std::string& command, const std::vector<std::string>& args);

 private:
  FileSystem& fs_;
  std::ostream& out_;
};

}  // namespace commands
}  // namespace hudisk
