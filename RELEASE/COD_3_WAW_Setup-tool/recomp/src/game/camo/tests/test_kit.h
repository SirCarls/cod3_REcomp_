// A very small test kit for the game's camo and glove classes: no framework, so the tests build anywhere the game
// builds.
// A test is a function that takes a TestRun and calls Check on it; main() runs each and prints what failed.
#pragma once

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace cod3::camo::tests {

class TestRun {
 public:
  // Records a failure (with the place it was checked) when `passed` is false.
  void Check(bool passed, const char* what, const char* file, int line) {
    ++checks_;
    if (passed) return;
    if (++failures_ <= kMostPrinted) std::printf("  FAILED %s:%d  %s\n", file, line, what);
  }
  int checks() const { return checks_; }
  int failures() const { return failures_; }

 private:
  static constexpr int kMostPrinted = 3;  // per test: the first few failures say enough
  int checks_ = 0, failures_ = 0;
};

#define CHECK(run, condition) (run).Check((condition), #condition, __FILE__, __LINE__)

// A repeatable stream of numbers for made-up test pictures (the same on every machine).
class TestNumbers {
 public:
  explicit TestNumbers(uint32_t seed) : state_(seed ? seed : 1) {}
  uint32_t Next() {
    state_ ^= state_ << 13, state_ ^= state_ >> 17, state_ ^= state_ << 5;
    return state_;
  }
  uint8_t Byte() { return uint8_t(Next() >> 24); }

 private:
  uint32_t state_;
};

struct NamedTest {
  std::string name;
  std::function<void(TestRun&)> body;
};

// Each test file adds its tests to the list main() runs.
class TestList {
 public:
  static std::vector<NamedTest>& All() {
    static std::vector<NamedTest> tests;
    return tests;
  }
  TestList(std::string name, std::function<void(TestRun&)> body) { All().push_back({std::move(name), std::move(body)}); }
};

#define TEST_CASE(name)                                                        \
  static void name(::cod3::camo::tests::TestRun& run);                         \
  static const ::cod3::camo::tests::TestList name##_listed(#name, name);       \
  static void name([[maybe_unused]] ::cod3::camo::tests::TestRun& run)

}  // namespace cod3::camo::tests
