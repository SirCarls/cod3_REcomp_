// ngl_side/hd_pictures/pictures_ahead.inc: asks for HD pictures before anything that shows them is drawn.
// Not compiled on its own: ngl_side.cpp includes it after hd_picture_recipe.inc.
//
// The game announces every texture of a level or an area when it has loaded it, before it shows the area
// (game/texture_announcements.cpp). Which HD picture it needs, if any, is only known from a hash of its pixels, so a
// worker thread finds out, on a copy: the game can give the memory back at any time.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)

// How many bytes of the game's textures may wait as copies to be looked at. On a PC with little memory a level's
// textures must not all lie there twice.
class CopyRoom {
 public:
  // One copy's part of the room, held for as long as it lives.
  class Share {
   public:
    Share(CopyRoom& room, uint64_t bytes) : room_(room), bytes_(bytes) { room_.taken_ += bytes_; }
    ~Share() { room_.taken_ -= bytes_; }
    Share(const Share&) = delete;
    Share& operator=(const Share&) = delete;

   private:
    CopyRoom& room_;
    const uint64_t bytes_;
  };

  bool IsFull() const { return taken_ >= kMost; }

 private:
  static constexpr uint64_t kMost = uint64_t{48} << 20;
  std::atomic<uint64_t> taken_{0};
};

// Asks for HD pictures as soon as the game loads their textures, before anything draws them. Used by the game's thread
// (Arrived, Left), the loader's threads (Identify) and the drawing thread (the rest). Its lock may be held while the
// loader is called, never the other way round.
class PicturesAhead {
 public:
  explicit PicturesAhead(texture_loading::TextureLoader& loader) : loader_(loader) {}

  // A texture of the game's is in memory, complete, at this record.
  void Arrived(uint8_t* base, uint32_t record) {
    uint32_t fetch[6];
    if (TexturePack::InUse().empty() || copies_.IsFull()) return;
    if (!Pointer(record) || (g::ReadU32(base, record + kTextureFlags) & kTextureAnimated)) return;
    if (!ReadFetch(base, g::ReadU32(base, record + kTextureDirect3D), fetch)) return;
    const GameTextureReader reader(base, fetch);
    auto copy = std::make_shared<Copy>();
    if (!reader.HasDxtBlocks() || !reader.ReadTop(copy->texture)) return;
    copy->share.emplace(copies_, copy->texture.bytes.size());
    copy->channel_order = reader.channel_order();
    copy->alpha = AlphaRule{REXCVAR_GET(cod3_debug_ngl_side_keep_coverage) ? AlphaRule::Kind::kKeepCoverage
                                                                          : AlphaRule::Kind::kAsItIs};

    const std::lock_guard<std::mutex> lock(mutex_);
    Forget(record);
    Request& request = requests_[record];
    request.ticket = copy->ticket = ++last_ticket_;
    request.page = reader.top_address();
    auto recipe = std::make_shared<HdPictureRecipe>();
    texture_loading::TextureRequest asked;
    asked.name = "ahead";
    asked.measure = [this, record, copy, recipe](const texture_loading::StopSignal&) mutable {
      *recipe = RecipeFor(*copy);
      const uint64_t ticket = copy->ticket;
      copy.reset();  // the game's pixels aren't needed any more
      const texture_loading::TextureSizes sizes = recipe->Sizes();
      Identify(record, ticket, *recipe, sizes.texture_bytes);
      return sizes;
    };
    asked.prepare = [recipe](const texture_loading::StopSignal& stop) {
      texture_loading::PreparedTextures made;
      made.textures.push_back(recipe->Make(stop));
      return made;
    };
    request.id = loader_.Ask(std::move(asked));
  }

  // The game gives the texture's memory back.
  void Left(uint32_t record) {
    const std::lock_guard<std::mutex> lock(mutex_);
    Forget(record);
    left_.push_back(record);
  }

  // The records of the textures that left since the last call.
  std::vector<uint32_t> TakeLeft() {
    const std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(left_, {});
  }

  // Graphics memory that pictures loaded ahead may still fill.
  void SetRoom(uint64_t bytes) {
    const std::lock_guard<std::mutex> lock(mutex_);
    room_ = bytes;
  }

  // The picture is needed now. The request for it, which is the caller's from here on, or none. `page` is where the
  // texture lies: a request that hasn't found out yet what it is for, and is for the same texture, is dropped, since
  // the caller will ask by itself.
  std::optional<texture_loading::RequestId> Claim(const PictureName& name, uint32_t page) {
    const std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = requests_.begin(); it != requests_.end(); ++it) {
      const Request& request = it->second;
      if (request.picture ? !(request.picture->name == name) : request.page != page) continue;
      const texture_loading::RequestId id = request.id;
      const bool known = request.picture.has_value();
      requests_.erase(it);
      if (known) return id;
      loader_.Cancel(id);
      return std::nullopt;
    }
    return std::nullopt;
  }

  struct Picture {
    PictureName name;
    bool cut_out = false;
    uint64_t bytes = 0;
  };
  struct Finished {
    uint32_t record = 0;
    std::optional<Picture> picture;  // none: the packs have no picture for it, or there is no room
  };
  // The loader has returned this request. None: it isn't one of these.
  std::optional<Finished> Finish(texture_loading::RequestId id) {
    const std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = requests_.begin(); it != requests_.end(); ++it) {
      if (it->second.id != id) continue;
      Finished finished{it->first, it->second.picture};
      requests_.erase(it);
      return finished;
    }
    return std::nullopt;
  }

 private:
  static constexpr float kLookedAt = 1.0f;  // the loader's distance: later than those at 0

  // A texture's top level as it was when the game announced it.
  struct Copy {
    StoredTexture texture;
    std::optional<CopyRoom::Share> share;
    uint32_t channel_order = 0;
    AlphaRule alpha;
    PackRules rules = PackRules::Now();
    uint64_t ticket = 0;
  };
  struct Request {
    texture_loading::RequestId id = 0;
    uint64_t ticket = 0;             // tells it from an earlier texture at the same record
    uint32_t page = 0;               // where its pixels lie
    std::optional<Picture> picture;  // once a worker has found out
  };

  // Worker threads. Throws when the packs have no picture for it.
  static HdPictureRecipe RecipeFor(const Copy& copy) {
    GamePackedTexture packed;
    if (!packed.Make(copy.texture)) throw std::runtime_error("not read");
    const std::vector<uint8_t>& blocks = packed.levels()[0];
    HdPictureRecipe recipe;
    recipe.name.key = Xxh64(blocks.data(), blocks.size());
    recipe.name.channel_order = copy.channel_order;
    recipe.entry = TexturePack::InUse().Find(recipe.name.key);
    if (!recipe.entry || recipe.entry->format != copy.texture.format) throw std::runtime_error("not in the packs");
    if (!copy.rules.Allow(recipe.name.key, *recipe.entry)) throw std::runtime_error("not in this match");
    Format format{};
    FormatOf(copy.texture.format, &format);
    std::vector<uint8_t> bgra(static_cast<size_t>(packed.width()) * packed.height() * 4);
    DecodeSurfaceRows(blocks.data(), blocks.size(), format, copy.texture.format, 0, copy.channel_order, false,
                      (packed.width() + 3) / 4, 0, 0, packed.width(), packed.height(), 0, (packed.height() + 3) / 4,
                      bgra.data());
    recipe.original = OriginalAlpha(bgra, packed.width(), packed.height());
    if (recipe.original.cut_out()) recipe.name.alpha = copy.alpha;
    return recipe;
  }

  // Worker threads: what the request turned out to be for. Throws when it has to stop there.
  void Identify(uint32_t record, uint64_t ticket, const HdPictureRecipe& recipe, uint64_t bytes) {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto found = requests_.find(record);
    if (found == requests_.end() || found->second.ticket != ticket) throw std::runtime_error("no longer wanted");
    uint64_t asked_for = bytes;
    for (const auto& [other_record, other] : requests_) {
      if (other.picture) asked_for += other.picture->bytes;
    }
    if (asked_for > room_) throw std::runtime_error("no room ahead of need");
    found->second.picture = Picture{recipe.name, recipe.original.cut_out(), bytes};
    // Those that still have to be looked at go first: each holds a copy of the game's pixels until then.
    loader_.Hurry(found->second.id, texture_loading::Urgency::kSoon, kLookedAt);
  }

  void Forget(uint32_t record) {
    const auto found = requests_.find(record);
    if (found == requests_.end()) return;
    loader_.Cancel(found->second.id);
    requests_.erase(found);
  }

  texture_loading::TextureLoader& loader_;
  CopyRoom copies_;
  std::mutex mutex_;  // guards what follows
  std::unordered_map<uint32_t, Request> requests_;  // by the texture's record
  std::vector<uint32_t> left_;
  uint64_t last_ticket_ = 0;
  uint64_t room_ = 0;
};

#endif  // COD3_NGL_VK

}  // namespace
}  // namespace cod3::ngl_side
