#pragma once

#include <stdexcept>
#include <string>

namespace hudisk {

class Error : public std::runtime_error {
 public:
  explicit Error(const std::string& message) : std::runtime_error(message) {}
};

class UsageError : public std::exception {};

}  // namespace hudisk
