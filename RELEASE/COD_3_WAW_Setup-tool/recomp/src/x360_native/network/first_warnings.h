// Lets only the first warnings of a kind through, so that many damaged messages can't fill the log.
// [online-tests] 2026-12-22

#pragma once

#include <atomic>

namespace x360_native::network {

class FirstWarnings {
 public:
  explicit FirstWarnings(int most) : left_(most) {}

  bool Next() { return left_.load() > 0 && left_.fetch_sub(1) > 0; }

 private:
  std::atomic<int> left_;
};

}  // namespace x360_native::network
