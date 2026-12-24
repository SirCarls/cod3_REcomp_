// xplat/disc_program_rex.hpp: the disc edition check (xplat/disc_program_start.h) for the games on the ReXGlue SDK.
// Each one calls it first in its OnPreSetup, before the graphics and the window start. [portable-1221] 2026-12-22
//
//     #define XPLAT_DISC_PROGRAM_FILE "generated/cod3_disc_program.inc"
//     #include <xplat/disc_program_rex.hpp>
//     ...
//     xplat::StopUnlessDiscProgramFits("cod3", xplat_this_disc_program, game_data_root());
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <rex/logging.h>

#include <xplat/disc_program_start.h>

namespace xplat {

// Compares the program file in the game folder with the one this build was translated from. A file that can't be read is
// left to the SDK, which says so itself.
inline void StopUnlessDiscProgramFits(const char* program_name, const xplat_disc_program& program,
                                      const std::filesystem::path& game_files) {
  if (!program.file) {
    REXLOG_INFO("{}: this build doesn't say which disc it was made from; nothing compared", program_name);
    return;
  }
  std::ifstream file(game_files / program.file, std::ios::binary);
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  if (bytes.empty()) return;

  char sha1[XPLAT_SHA1_TEXT];
  xplat_sha1(bytes.data(), bytes.size(), sha1);
  if (xplat_disc_program_fits(&program, sha1)) {
    REXLOG_INFO("{}: {} is from {}", program_name, program.file, xplat_disc_edition_of(&program, sha1)->name);
    return;
  }
  REXLOG_ERROR("{}: {} has SHA-1 {}; this build was made from {}", program_name, program.file, sha1,
               program.editions[0].sha1);
  if (xplat_environment_says_yes("XPLAT_ANY_DISC_PROGRAM")) return;

  const std::u8string path = (game_files / program.file).u8string();
  char message[XPLAT_DISC_PROGRAM_MESSAGE];
  xplat_disc_program_message(message, sizeof message, xplat_game_title(program_name),
                             reinterpret_cast<const char*>(path.c_str()), &program, sha1);
  REXLOG_ERROR("{}", message);
  rex::FlushLogging();
  xplat_stop_for_other_disc(program_name, message, nullptr);  // the log was written out above
}

}  // namespace xplat
