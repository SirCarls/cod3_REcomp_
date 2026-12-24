// For tests: counts the checks and prints the ones that fail.
#pragma once

#include <iostream>
#include <string>
#include <utility>

class Checks {
 public:
  explicit Checks(std::string name) : name_(std::move(name)) {}

  void That(bool good, const std::string& what) {
    ++all_;
    if (good) return;
    ++failed_;
    std::cout << "FAILED: " << what << "\n";
  }
  // The program's exit code.
  int Report() const {
    std::cout << name_ << ": " << all_ - failed_ << " of " << all_ << " checks good\n";
    return failed_ ? 1 : 0;
  }

 private:
  const std::string name_;
  int all_ = 0, failed_ = 0;
};
