// ngl_side/hd_pictures/hd_pictures.inc: the HD pictures in graphics memory, and those on their way there.
// Not compiled on its own: ngl_side.cpp includes it after pictures_ahead.inc.
//
// Reading and unpacking one takes 10 to 350 ms, and it used to happen on the drawing thread, in the frame that first
// showed it: the game froze that long (dev/agents/microstutter/ROOT-CAUSE.md, cause 3). Now worker threads do it:
//  - Most pictures are asked for when the game has loaded a level or an area, and are ready when first drawn.
//  - One that isn't ready is drawn with the game's own texture, which is right but less sharp, for the moment it takes.
//  - In menus and loading screens nobody is playing, so there it is waited for, as before.
//  - A level's first picture waits for all pictures of the level that has been loaded, those out of sight too.
//  - The player's own pack is always waited for: it may hide what the player doesn't want to see at all.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)

bool PutInPlaceOf(uint32_t stand_in, uint32_t texture);  // 30_resource_forgetting_and_worker.inc
void ForgetTexture(uint32_t id);
void GiveTextureBack(uint32_t id);  // 11_textures_and_cubes.inc

// A picture that a draw needs.
struct PictureWanted {
  PictureName name;
  const PackEntry* entry = nullptr;
  uint32_t page = 0;  // where the game's texture lies
};

// Gives a draw its HD picture, or the game's own texture until that is loaded.
// Drawing thread, with the RendererTurn when solids are being made; Arrived and Left on the game's thread.
class HdPictures {
 public:
  static HdPictures& Shared() {
    static HdPictures* const pictures = new HdPictures;  // never destroyed: the game's threads end with the program
    return *pictures;
  }

  struct Texture {
    uint32_t id = 0;       // ngl_vk's number; 0: none
    bool cut_out = false;  // it has see-through parts
  };

  void Arrived(uint8_t* base, uint32_t record) { ahead_.Arrived(base, record); }
  void Left(uint32_t record) { ahead_.Left(record); }

  // Which picture of the packs takes this texture's place, if any.
  std::optional<PictureWanted> WantedFor(uint8_t* base, const uint32_t* fetch, const AlphaRule& alpha) const {
    const TexturePack& pack = TexturePack::InUse();
    if (pack.empty()) return std::nullopt;
    uint64_t key;
    uint32_t format;
    if (!TextureKeyFetch(base, fetch, key, format)) return std::nullopt;
    const PackEntry* const entry = pack.Find(key);
    if (!entry || entry->format != format || !PackRules::Now().Allow(key, *entry)) return std::nullopt;
    return PictureWanted{{key, (fetch[3] >> 1) & 0xFFF, alpha}, entry, TexturePage(fetch[1])};
  }

  // Before a level's first picture is made: finishes everything that was asked for while the level loaded, so that
  // nothing of it changes under the player's eyes. This thread helps the workers.
  void FinishLevelLoad() {
    if (stage_ != Stage::kFirstPicture) return;
    const Clock::time_point start = Clock::now();
    const uint32_t loaded_before = tally_.loaded_ahead;
    while (loader_.HelpUntilReady()) {
      std::optional<texture_loading::ReadyTexture> ready = loader_.TakeReady();
      if (!ready) break;
      Place(*ready);
      TellRoomAhead();
    }
    if (tally_.loaded_ahead == loaded_before) return;
    REXLOG_INFO("cod3: ngl side: HD pictures: {} more were ready before the level's first picture, which waited "
                "{:.0f} ms",
                tally_.loaded_ahead - loaded_before,
                std::chrono::duration<double, std::milli>(Clock::now() - start).count());
  }

  // The picture, when it was loaded ahead. It is the caller's from then on, to give back with GiveTextureBack.
  Texture TakeLoadedAhead(const PictureWanted& wanted) {
    for (auto it = loaded_ahead_.begin(); it != loaded_ahead_.end(); ++it) {
      PictureName name = wanted.name;
      if (!it->cut_out) name.alpha = AlphaRule{};  // nothing to be done to its alpha, however it is drawn
      if (!(it->name == name)) continue;
      const Texture taken{it->id, it->cut_out};
      loaded_ahead_.erase(it);
      ++tally_.ready_in_time;
      return taken;
    }
    return {};
  }

  // Whether a draw waits for it: see the top of this file.
  bool IsWaitedFor(const PictureWanted& wanted) const {
    return (stage_ != Stage::kPlaying || wanted.entry->user) && memory_.FitsWithoutUnused(EstimatedBytes(wanted));
  }

  // Makes the picture here and now: its number, the caller's to give back; 0 when it can't be made.
  uint32_t MakeNow(const PictureWanted& wanted, OriginalAlpha original) {
    const HdPictureRecipe recipe = RecipeFor(wanted, std::move(original));
    if (const auto request = ahead_.Claim(recipe.name, wanted.page)) loader_.Cancel(*request);
    try {
      static const auto never = std::make_shared<const std::atomic<bool>>(false);
      const uint32_t id = HandOver(recipe.Make(texture_loading::StopSignal(never)));
      tally_.waited_for += id != 0;
      return id;
    } catch (const std::exception& problem) {
      SayUnusable(wanted.entry->file, problem.what());
      return 0;
    }
  }

  // Asks for the picture. `stand_in`, the texture drawn until then, is replaced by it at the start of a later frame.
  void AskFor(const PictureWanted& wanted, OriginalAlpha original, uint32_t stand_in) {
    HdPictureRecipe recipe = RecipeFor(wanted, std::move(original));
    for (auto& [id, asked] : asked_) {
      if (!(asked.name == recipe.name)) continue;
      asked.stand_ins.push_back(stand_in);
      request_of_[stand_in] = id;
      return;
    }
    const uint64_t bytes = EstimatedBytes(wanted);
    if (!memory_.FitsWithoutUnused(bytes_asked_for_ + bytes)) {
      left_out_[stand_in] = bytes;
      return;
    }
    Asked asked{recipe.name, wanted.entry, bytes, Clock::now(), {stand_in}};
    std::optional<texture_loading::RequestId> id = ahead_.Claim(recipe.name, wanted.page);
    if (id) {
      loader_.Hurry(*id, texture_loading::Urgency::kDrawnNow, 0.0f);
    } else {
      texture_loading::TextureRequest request;
      request.name = cod3::PathToUtf8(wanted.entry->file.filename());
      request.urgency = texture_loading::Urgency::kDrawnNow;
      const auto shared = std::make_shared<const HdPictureRecipe>(std::move(recipe));
      request.measure = [shared](const texture_loading::StopSignal&) { return shared->Sizes(); };
      request.prepare = [shared](const texture_loading::StopSignal& stop) {
        texture_loading::PreparedTextures made;
        made.textures.push_back(shared->Make(stop));
        return made;
      };
      id = loader_.Ask(std::move(request));
    }
    bytes_asked_for_ += bytes;
    request_of_[stand_in] = *id;
    asked_.emplace(*id, std::move(asked));
  }

  // Before a frame is built: takes over what the worker threads have finished.
  void BeginFrame() {
    const Clock::time_point now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - last_frame_at_).count();
    last_frame_at_ = now;
    memory_.BeginFrame();
    memory_.SetLimit(GraphicsMemory::RoomForHdPictures());
    loader_.BeginFrame(seconds, stage_ != Stage::kPlaying);
    GiveBackLeft();
    // Between two levels only what is drawn now: graphics memory is about to be emptied for the new level.
    const auto least_urgent =
        stage_ == Stage::kNoLevel ? texture_loading::Urgency::kDrawnNow : texture_loading::Urgency::kWhenIdle;
    while (std::optional<texture_loading::ReadyTexture> ready = loader_.TakeReady(least_urgent)) Place(*ready);
    GiveBackOverLimit();
    TryLeftOut();
    TellRoomAhead();
  }


  // The caller names a texture it draws in this frame.
  void Used(uint32_t id) {
    if (const auto found = holds_.find(id); found != holds_.end()) memory_.Used(found->second);
  }

  // A texture number is gone: given back, or taken by ngl_vk for another texture.
  void Gone(uint32_t id) {
    left_out_.erase(id);
    if (const auto held = holds_.find(id); held != holds_.end()) {
      memory_.Released(held->second);
      holds_.erase(held);
    }
    const auto waiting = request_of_.find(id);
    if (waiting == request_of_.end()) return;
    const auto asked = asked_.find(waiting->second);
    request_of_.erase(waiting);
    if (asked == asked_.end()) return;
    std::erase(asked->second.stand_ins, id);
    if (!asked->second.stand_ins.empty()) return;
    loader_.Cancel(asked->first);
    bytes_asked_for_ -= asked->second.bytes;
    asked_.erase(asked);
  }

  // ngl_vk has forgotten every texture. What is being prepared ahead stays: it is for the level that comes.
  void ForgetEverything() {
    for (const auto& [id, asked] : asked_) loader_.Cancel(id);
    asked_.clear();
    request_of_.clear();
    left_out_.clear();
    bytes_asked_for_ = 0;
    tally_.lost_ahead += loaded_ahead_.size();
    loaded_ahead_.clear();
    holds_.clear();
    memory_.ForgetEverything();
  }

  // The game leaves its level, and loads another or goes to a menu.
  void LevelEnds() { stage_ = Stage::kNoLevel; }
  // The new level is there, and graphics memory was emptied for it.
  void LevelBegins() { stage_ = Stage::kFirstPicture; }
  // A frame that showed a level has been drawn.
  void WorldDrawn() { stage_ = Stage::kPlaying; }

  // What happened since the last call, for the log.
  std::string Report() {
    const Tally t = std::exchange(tally_, Tally{});
    const texture_loading::TextureLoader::Progress work = loader_.GetProgress();
    char text[320];
    std::snprintf(text, sizeof text,
                  "HD pictures: %.0f of %.0f MB held; since the last line: %u loaded ahead, %u of them ready when first "
                  "drawn, %u drawn as the game's own first (at most %.0f ms), %u waited for, %u lost ahead at a level "
                  "change, %u given back; %zu left out for want of room; %u waiting, %u in work",
                  memory_.held_bytes() / kMegabyte, GraphicsMemory::RoomForHdPictures() / kMegabyte, t.loaded_ahead,
                  t.ready_in_time, t.replaced, t.longest_stand_in_ms, t.waited_for, t.lost_ahead, t.given_back,
                  left_out_.size(), work.waiting, work.running);
    return text;
  }

 private:
  using Clock = std::chrono::steady_clock;
  static constexpr double kMegabyte = 1024.0 * 1024.0;
  // Threads the game keeps busy by itself: its main thread, the drawing thread, the render job and the sound.
  static constexpr int kBusyGameThreads = 4;
  static constexpr int kMostWorkers = 4;
  // One picture of 2048 x 2048 needs about 27 MB while it is made.
  static constexpr uint64_t kMostPreparedBytes = uint64_t{128} << 20;
  // ngl_vk waits for the graphics card when a frame's new textures pass 48 MB; the game's own come on top of these.
  static constexpr uint64_t kMostUploadedAFrame = uint64_t{24} << 20;
  static constexpr double kUploadedASecond = 300.0 * kMegabyte;
  static constexpr uint64_t kFramesInFlight = 2;
  // Left out for want of room: tried again once there is this much more than it needs, so that two pictures don't
  // take turns.
  static constexpr uint64_t kSpareRoom = uint64_t{64} << 20;

  enum class Stage : uint8_t { kNoLevel, kFirstPicture, kPlaying };

  // In graphics memory, and not drawn yet.
  struct LoadedAhead {
    uint32_t record = 0;  // the game's texture it was loaded for
    PictureName name;
    bool cut_out = false;
    uint32_t id = 0;
  };
  // Asked for by a draw.
  struct Asked {
    PictureName name;
    const PackEntry* entry;
    uint64_t bytes;
    Clock::time_point at;
    std::vector<uint32_t> stand_ins;
  };
  struct Tally {
    uint32_t loaded_ahead = 0, ready_in_time = 0, replaced = 0, waited_for = 0, given_back = 0;
    uint32_t lost_ahead = 0;
    double longest_stand_in_ms = 0.0;
  };

  HdPictures()
      : loader_({std::min(kMostWorkers, texture_loading::SpareWorkers(kBusyGameThreads)), kMostPreparedBytes,
                 kMostUploadedAFrame, kUploadedASecond}),
        ahead_(loader_),
        memory_(kFramesInFlight) {
    ahead_.SetRoom(kAheadBeforeFirstFrame);
  }

  static HdPictureRecipe RecipeFor(const PictureWanted& wanted, OriginalAlpha original) {
    HdPictureRecipe recipe{wanted.entry, wanted.name, std::move(original)};
    if (!recipe.original.cut_out()) recipe.name.alpha = AlphaRule{};
    return recipe;
  }

  // Before its file has been opened: the packs' pictures are twice the original's size, with all smaller levels.
  static uint64_t EstimatedBytes(const PictureWanted& wanted) {
    return static_cast<uint64_t>(wanted.entry->width) * 2 * wanted.entry->height * 2 * 4 * 4 / 3;
  }

  static void SayUnusable(const std::filesystem::path& file, const std::string& why) {
    static std::unordered_set<std::string> said;
    const std::string name = cod3::PathToUtf8(file.filename());
    if (said.insert(name).second) REXLOG_INFO("cod3: ngl side: can't use {}: {}", name, why);
  }

  static uint32_t BlockKind(texture_loading::PixelLayout layout) {
    switch (layout) {
      case texture_loading::PixelLayout::kBc1: return NGL_VK_BLOCKS_BC1;
      case texture_loading::PixelLayout::kBc2: return NGL_VK_BLOCKS_BC2;
      case texture_loading::PixelLayout::kBc3: return NGL_VK_BLOCKS_BC3;
      case texture_loading::PixelLayout::kBc7: return NGL_VK_BLOCKS_BC7;
      default: return 0;
    }
  }

  // The picture to the renderer; 0 when it doesn't take it.
  uint32_t HandOver(const texture_loading::PreparedTexture& picture) {
    std::vector<const void*> levels;
    for (const std::vector<uint8_t>& level : picture.levels) levels.push_back(level.data());
    const uint32_t count = static_cast<uint32_t>(levels.size());
    const uint32_t kind = BlockKind(picture.layout);
    const uint32_t id = kind ? ngl_vk_texture_blocks(kind, levels.data(), count, picture.width, picture.height)
                             : ngl_vk_texture_levels(levels.data(), count, picture.width, picture.height);
    if (id) holds_[id] = memory_.Hold({id}, picture.Bytes());
    return id;
  }

  void Place(const texture_loading::ReadyTexture& ready) {
    if (const auto ahead = ahead_.Finish(ready.id)) {
      if (ready.count && ahead->picture) PlaceAhead(*ahead, ready.texture);
      return;
    }
    const auto found = asked_.find(ready.id);
    if (found == asked_.end()) return;
    const Asked asked = std::move(found->second);
    asked_.erase(found);
    bytes_asked_for_ -= asked.bytes;
    if (!ready.count) SayUnusable(asked.entry->file, ready.refusal);
    for (const uint32_t stand_in : asked.stand_ins) {
      if (!ready.count || !request_of_.count(stand_in)) {  // unusable, or ngl_vk took the number back just now
        request_of_.erase(stand_in);
        continue;
      }
      const uint32_t id = HandOver(ready.texture);
      if (!request_of_.erase(stand_in) || !id || !PutInPlaceOf(stand_in, id)) {
        if (id) GiveTextureBack(id);
        continue;
      }
      ++tally_.replaced;
      tally_.longest_stand_in_ms =
          std::max(tally_.longest_stand_in_ms,
                   std::chrono::duration<double, std::milli>(Clock::now() - asked.at).count());
    }
  }

  void PlaceAhead(const PicturesAhead::Finished& ahead, const texture_loading::PreparedTexture& picture) {
    if (!TableHasRoom()) return;
    const uint32_t id = HandOver(picture);
    if (!id) return;
    loaded_ahead_.push_back({ahead.record, ahead.picture->name, ahead.picture->cut_out, id});
    ++tally_.loaded_ahead;
  }

  // ngl_vk's table of textures also has to hold the game's own; one that was never drawn is never taken back by it.
  static bool TableHasRoom() {
    ngl_vk_texture_counts counts{};
    ngl_vk_texture_pool(&counts);
    return counts.made < counts.room / 4 * 3;
  }

  // Loaded ahead for textures the game has given back without drawing them.
  void GiveBackLeft() {
    for (const uint32_t record : ahead_.TakeLeft()) {
      for (size_t at = loaded_ahead_.size(); at-- > 0;) {
        if (loaded_ahead_[at].record != record) continue;
        const uint32_t id = loaded_ahead_[at].id;
        loaded_ahead_.erase(loaded_ahead_.begin() + static_cast<std::ptrdiff_t>(at));
        GiveTextureBack(id);
        ++tally_.given_back;
      }
    }
  }

  void GiveBackOverLimit() {
    while (const std::optional<texture_loading::HoldId> hold = memory_.LongestUnusedOverLimit()) {
      const uint32_t id = memory_.Textures(*hold).front();
      std::erase_if(loaded_ahead_, [id](const LoadedAhead& ahead) { return ahead.id == id; });
      ForgetTexture(id);  // drawn again later, it is made and asked for again
      GiveTextureBack(id);
      ++tally_.given_back;
    }
  }

  // One a frame of the textures that stayed the game's own for want of room: forgotten, so that its next draw asks.
  void TryLeftOut() {
    for (const auto& [stand_in, bytes] : left_out_) {
      if (!memory_.Fits(bytes_asked_for_ + bytes + kSpareRoom)) continue;
      const uint32_t id = stand_in;
      ForgetTexture(id);
      GiveTextureBack(id);  // which takes it out of left_out_
      return;
    }
  }

  void TellRoomAhead() {
    const uint64_t limit = GraphicsMemory::RoomForHdPictures();
    const uint64_t taken = memory_.held_bytes() + bytes_asked_for_;
    ahead_.SetRoom(TableHasRoom() && taken < limit ? limit - taken : 0);
  }

  // Until the first frame says how much room there is, no more than any graphics card has.
  static constexpr uint64_t kAheadBeforeFirstFrame = uint64_t{256} << 20;

  texture_loading::TextureLoader loader_;
  PicturesAhead ahead_;
  texture_loading::TextureMemory memory_;
  std::unordered_map<uint32_t, texture_loading::HoldId> holds_;  // by texture number: every HD picture there is
  std::vector<LoadedAhead> loaded_ahead_;
  std::unordered_map<texture_loading::RequestId, Asked> asked_;
  std::unordered_map<uint32_t, texture_loading::RequestId> request_of_;  // by the number of the stand-in
  std::unordered_map<uint32_t, uint64_t> left_out_;  // the game's own, for want of room; the bytes it would take
  uint64_t bytes_asked_for_ = 0;
  Stage stage_ = Stage::kNoLevel;
  Clock::time_point last_frame_at_ = Clock::now();
  Tally tally_;
};

#endif  // COD3_NGL_VK

}  // namespace
}  // namespace cod3::ngl_side
