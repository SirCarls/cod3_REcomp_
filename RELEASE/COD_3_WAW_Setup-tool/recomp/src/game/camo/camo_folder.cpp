#include "game/camo/camo_folder.h"

#include <cstdlib>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cod3::camo {

std::filesystem::path CamoFolder::ProgramPath(std::error_code* error) {
#if defined(_WIN32)
  std::wstring name(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
  if (length == 0 || length >= name.size()) {
    *error = std::make_error_code(std::errc::no_such_file_or_directory);
    return {};
  }
  name.resize(length);
  return std::filesystem::path(name);
#else
  return std::filesystem::read_symlink("/proc/self/exe", *error);
#endif
}

std::filesystem::path CamoFolder::Find() {
  std::error_code error;
  const std::filesystem::path program = ProgramPath(&error);
  std::vector<std::filesystem::path> candidates;
  if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage)
    candidates.push_back(std::filesystem::path(appimage).parent_path());
  if (!error) {
    candidates.push_back(program.parent_path());
    candidates.push_back(program.parent_path().parent_path());
  }
  std::error_code ignored;
  std::filesystem::path game_folder = candidates.empty() ? std::filesystem::current_path(ignored) : candidates.front();
  for (const auto& candidate : candidates) {
    if (std::filesystem::exists(candidate / "assets" / "default.xex", ignored)) {
      game_folder = candidate;
      break;
    }
  }
  return game_folder / "data" / "cod3" / "camos";
}

}  // namespace cod3::camo
