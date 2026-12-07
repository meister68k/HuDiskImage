#include <string>
#include <vector>

#include "cli.hpp"
#include "encoding.hpp"

int main(int argc, char** argv) {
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
