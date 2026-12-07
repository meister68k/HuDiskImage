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

class Command {
 public:
  virtual ~Command() = default;
  virtual void execute(const std::vector<std::string>& args) = 0;

 protected:
  Command(FileSystem& fs, std::ostream& out) : fs_(fs), out_(out) {}

  FileSystem& fs_;
  std::ostream& out_;
};

class Ls : public Command {
 public:
  Ls(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

class Put : public Command {
 public:
  Put(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

class Get : public Command {
 public:
  Get(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

class Cat : public Command {
 public:
  Cat(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

class Mkdir : public Command {
 public:
  Mkdir(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

class Rmdir : public Command {
 public:
  Rmdir(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

class Rm : public Command {
 public:
  Rm(FileSystem& fs, std::ostream& out) : Command(fs, out) {}
  void execute(const std::vector<std::string>& args) override;
};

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
