// A folder of made-up arms, a counting renderer and a GlovesSystem over both, driven frame by frame as the game does:
// BeginFrame, then the surfaces of each player's arms. Files are read on the system's own threads, so a test that
// waits for a pair gives those threads real time.
#pragma once

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "camo_file_builder.h"
#include "counting_mesh_maker.h"
#include "counting_texture_maker.h"
#include "game/gloves/gloves_system.h"
#include "made_up_arms.h"
#include "made_up_game_arms.h"
#include "test_folder.h"

namespace cod3::gloves::tests {

class GlovesUnderTest {
 public:
  GlovesUnderTest() {
    system = std::make_unique<GlovesSystem>(&textures, &meshes, folder.path(),
                                            [this](const std::string& line) { log.push_back(line); });
    settings.pictures.cache_bytes = 64 << 20;
  }

  // A pair of arms with its three pictures. `crawl_u`: how fast the colour picture slides.
  void WriteArms(const std::string& id, float crawl_u = 0) const {
    folder.Write(id + ".c3arms", MadeUpArms::FileOf(MadeUpArms::Of({})));
    for (const char* picture : {"made_up_c", "made_up_n", "made_up_s"})
      WritePicture(id, picture, picture == std::string("made_up_c") ? crawl_u : 0.0f);
  }
  void WritePicture(const std::string& id, const std::string& picture, float crawl_u = 0) const {
    using camo::tests::TestPictures;
    camo::tests::CamoFileBuilder builder;
    builder.speeds.pattern.u = crawl_u;
    builder.maps.push_back(TestPictures::Map(camo::MapKind::Colour, camo::PixelFormat::Rgba8, 16, 16, 5, 7));
    std::filesystem::create_directories(folder.path() / id);
    folder.Write(id + "/" + picture + ".c3camo", builder.Bytes());
  }

  void BeginFrame(double seconds = 1.0 / 60.0) {
    meshes.NextFrame();
    system->BeginFrame(settings, seconds);
  }
  // The arms' main surface as the game hands it over.
  static GameSurface Arms(uint32_t object = 100) { return {object, 7, "w_usarms_new_c"}; }

  // Frames until this player's arms are drawn as `id` (a few seconds at most). The surfaces of the last frame are
  // in `drawn`.
  bool FramesUntilWorn(int player, const std::string& gun, const GameArms& game, const std::string& id) {
    for (int frame = 0; frame < kMostWaitingFrames; ++frame) {
      BeginFrame();
      drawn.clear();
      const Instead instead = system->Draw(player, gun, Arms(), game, 100, &drawn);
      if (instead == Instead::Ours && MadeUpOf(drawn) == id) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
  }
  // Which pair the drawn surfaces belong to, by the log's "loaded" lines: meshes are handed out in that order.
  std::string MadeUpOf(const std::vector<WornSurface>& surfaces) const {
    if (surfaces.empty()) return "";
    uint32_t number = 0;
    for (const std::string& line : log)
      if (const size_t end = line.find(" loaded: 1 surfaces"); end != std::string::npos && ++number == surfaces[0].mesh)
        return line.substr(0, end);
    return "";
  }
  long LinesSaying(const std::string& words) const {
    return std::count_if(log.begin(), log.end(), [&](const std::string& line) { return line.find(words) != std::string::npos; });
  }

  camo::tests::TestFolder folder{"gloves"};
  camo::tests::CountingTextureMaker textures;
  CountingMeshMaker meshes;
  std::vector<std::string> log;
  GlovesSettings settings;
  std::vector<WornSurface> drawn;
  std::unique_ptr<GlovesSystem> system;

 private:
  static constexpr int kMostWaitingFrames = 5000;
};

}  // namespace cod3::gloves::tests
