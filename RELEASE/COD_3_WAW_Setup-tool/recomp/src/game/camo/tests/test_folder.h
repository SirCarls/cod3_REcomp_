// A folder of camo files for one test, made in the system's temporary folder and removed again when the test ends.
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace cod3::camo::tests {

class TestFolder {
 public:
  explicit TestFolder(const std::string& name) {
    static int serial = 0;
    // The time makes the name this run's own, so two test runs at once don't share a folder.
    const long long now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                              std::chrono::system_clock::now().time_since_epoch()).count();
    path_ = std::filesystem::temp_directory_path() /
            ("camo_tests_" + name + "_" + std::to_string(++serial) + "_" + std::to_string(now));
    std::filesystem::create_directories(path_);
  }
  ~TestFolder() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }
  TestFolder(const TestFolder&) = delete;
  TestFolder& operator=(const TestFolder&) = delete;

  const std::filesystem::path& path() const { return path_; }

  void Write(const std::string& file_name, const std::vector<uint8_t>& bytes) const {
    std::ofstream file(path_ / file_name, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  }
  void WriteText(const std::string& file_name, const std::string& text) const {
    std::ofstream file(path_ / file_name, std::ios::binary);
    file << text;
  }
  // A camo by its id.
  void WriteCamo(const std::string& id, const std::vector<uint8_t>& bytes) const { Write(id + ".c3camo", bytes); }

 private:
  std::filesystem::path path_;
};

}  // namespace cod3::camo::tests
