#include "game/camo/camo_store.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace cod3::camo {
namespace {

bool SameRules(const PrepareRules& a, const PrepareRules& b) {
  return a.largest_side == b.largest_side && a.block_support.bc1 == b.block_support.bc1 &&
         a.block_support.bc2 == b.block_support.bc2 && a.block_support.bc3 == b.block_support.bc3 &&
         a.block_support.bc7 == b.block_support.bc7;
}

}  // namespace

CamoLayer LiveCamo::LayerNow() const {
  CamoLayer layer;
  layer.colour = ColourNow();
  layer.specular = maps.specular, layer.environment = maps.environment, layer.glow = maps.glow;
  layer.scale = scale;
  layer.pattern = motion.pattern().so_far();
  layer.glow_first = motion.glow_first().so_far(), layer.glow_second = motion.glow_second().so_far();
  layer.is_paint = maps.specular == 0;
  return layer;
}

CamoStore::CamoStore(TextureMaker* maker, const std::filesystem::path& folder, Log log)
    : maker_(maker), log_(std::move(log)), reader_(folder) {}

// The player's cap and the GPU's limit, whichever is smaller (0 means no limit); blocks only while the GPU takes them.
PrepareRules CamoStore::RulesNow(const StoreSettings& settings) const {
  PrepareRules rules;
  const uint32_t gpu_limit = maker_->LargestSide();
  const bool both = settings.largest_side && gpu_limit;
  rules.largest_side = both ? std::min(settings.largest_side, gpu_limit) : std::max(settings.largest_side, gpu_limit);
  const bool blocks_allowed = !settings.decode_blocks_on_cpu && !blocks_refused_;
  rules.block_support = blocks_allowed ? maker_->Blocks() : BlockSupport::None();
  return rules;
}

void CamoStore::BeginFrame(const StoreSettings& settings, double seconds_since_last_frame) {
  ++frame_;
  for (auto& [id, camo] : live_) camo.motion.Advance(seconds_since_last_frame, settings.speed_scale);

  const bool read_again = read_again_.exchange(false);
  if (read_again) GiveBackEverything();
  if (retry_refused_.exchange(false) || read_again) {
    refused_.clear();
    smaller_side_.clear();
  }

  // Camos prepared by other rules (the player changed the size cap, or blocks stopped working) are made again.
  const PrepareRules rules = RulesNow(settings);
  if (rules_ && !SameRules(*rules_, rules)) GiveBackEverything();
  rules_ = rules;

  worn_last_frame_ = std::move(worn_);
  worn_.clear();
  AskForWorn(rules);
  pacer_.BeginFrame(seconds_since_last_frame);
  if (!upload_) StartNextUpload(settings.cache_bytes);
  if (upload_) ContinueUpload();
  GiveBackUnwornPastCache(settings.cache_bytes);
  Publish();

  if (seconds_since_last_frame > 0.0) seconds_since_motion_lines_ += seconds_since_last_frame;
  if (settings.log_motion && seconds_since_motion_lines_ >= kSecondsBetweenMotionLines) LogMotion(settings.speed_scale);
}

// Debug: where each moving camo a gun wears stands, with the real time it has moved for. A check made from two of
// these lines (place against time) holds at any frame rate, whenever the lines happen to be written. The count of
// drawn frames lets the same two lines say what the frame rate was while the camo moved. A glow's two copies have
// places of their own.
void CamoStore::LogMotion(double speed_scale) {
  seconds_since_motion_lines_ = 0;
  for (const auto& [id, camo] : live_) {
    if (!WornLately(camo) || !camo.motion.is_moving()) continue;
    const CamoLayer layer = camo.LayerNow();
    char place[200], glow[120] = "";
    std::snprintf(place, sizeof place,
                  " moving: %.4f s, offset %.4f %.4f, frame %u of %zu, speed %.2f, drawn frame %llu",
                  camo.motion.seconds_advanced(), double(layer.pattern.right), double(layer.pattern.down),
                  camo.motion.frame(), camo.maps.colour_frames.size(), speed_scale,
                  static_cast<unsigned long long>(frame_));
    if (layer.glow)
      std::snprintf(glow, sizeof glow, ", glow at %.4f %.4f and %.4f %.4f", double(layer.glow_first.right),
                    double(layer.glow_first.down), double(layer.glow_second.right), double(layer.glow_second.down));
    log_(id + place + glow);
  }
}

const LiveCamo* CamoStore::Wear(const std::string& id) {
  const auto found = live_.find(id);
  if (found != live_.end()) {
    found->second.last_worn_frame = frame_;
    return &found->second;
  }
  if (!refused_.count(id) && !no_room_.count(id)) worn_.insert(id);
  return nullptr;
}

// The rules for one camo: everyone's, with a smaller size for a camo the renderer couldn't make at its own.
PrepareRules CamoStore::RulesFor(const std::string& id, const PrepareRules& rules) const {
  const auto smaller = smaller_side_.find(id);
  if (smaller == smaller_side_.end()) return rules;
  PrepareRules own = rules;
  own.largest_side = rules.largest_side ? std::min(rules.largest_side, smaller->second) : smaller->second;
  return own;
}

void CamoStore::AskForWorn(const PrepareRules& rules) {
  for (const std::string& id : worn_last_frame_) {
    const bool already = live_.count(id) || asked_.count(id) || (upload_ && upload_->id == id);
    if (already) continue;
    if (!reader_.Ask(id, RulesFor(id, rules))) break;   // the queue is full: the rest is asked for when next worn
    asked_.insert(id);
  }
}

// Takes one finished camo from the reading thread, if there is one that can be used.
void CamoStore::StartNextUpload(uint64_t cache_bytes) {
  std::optional<ReadOutcome> outcome = reader_.TakeFinished();
  if (!outcome) return;
  asked_.erase(outcome->id);
  if (!outcome->camo) {
    refused_.insert(outcome->id);
    ++counts_.refused;
    log_(outcome->id + ".c3camo is not used: " + outcome->refusal);
    return;
  }
  // A camo no gun wears any more (the player chose another while it was being read) is treated like any other
  // unworn camo: it is loaded only if the cache has room for it. It is read again if it is worn again.
  const bool still_worn = worn_last_frame_.count(outcome->id) != 0;
  if (!still_worn && UnwornBytes() + outcome->camo->Bytes() > cache_bytes) return;
  upload_.emplace();
  upload_->id = std::move(outcome->id);
  upload_->prepared = std::move(*outcome->camo);
  upload_->description = upload_->prepared.Description();
  upload_->made.maps.colour_frames.resize(upload_->prepared.maps.colour_frames.size());
}

// Hands the next pictures to the renderer, as many as this frame's allowance lets through.
void CamoStore::ContinueUpload() {
  CamoMaps<GpuPicture>& pictures = upload_->prepared.maps;
  LiveCamo& made = upload_->made;
  for (; upload_->next_map < pictures.size(); ++upload_->next_map) {
    GpuPicture& picture = pictures.At(upload_->next_map);
    const uint64_t bytes = picture.Bytes();
    if (bytes == 0) continue;   // the camo has no such map
    if (!pacer_.Allows(bytes)) return;
    const MakeOutcome outcome = maker_->Make(picture);
    pacer_.Spent(bytes);
    if (!outcome.texture) {
      AbandonUpload(WhyItFailed(outcome, picture), std::max(picture.width, picture.height));
      return;
    }
    made.maps.At(upload_->next_map) = outcome.texture;
    made.bytes += bytes;
    picture = GpuPicture();   // the renderer has its own copy now
  }
  FinishUpload();
}

void CamoStore::FinishUpload() {
  const PreparedCamo& prepared = upload_->prepared;
  LiveCamo& made = upload_->made;
  made.scale = prepared.scale;
  made.motion = CamoMotion(prepared.speeds, uint32_t(made.maps.colour_frames.size()));
  made.last_worn_frame = frame_;
  live_[upload_->id] = std::move(made);
  ++counts_.made;
  log_(upload_->id + " loaded: " + upload_->description);
  upload_.reset();
}

bool CamoStore::BlocksCanBeMade(PixelFormat format) {
  GpuPicture one_block;
  one_block.blocks = true, one_block.format = format;
  one_block.width = one_block.height = 4;
  one_block.levels.emplace_back(LevelMath::BlockBytes(format), uint8_t(0));
  const MakeOutcome outcome = maker_->Make(one_block);
  if (outcome.texture) maker_->Free(outcome.texture);
  return outcome.texture != 0 || outcome.table_full;   // a full table says nothing against blocks
}

// The renderer only says that it made nothing. A full table it counts itself; a GPU that takes no blocks refuses
// even one block; what is left is a picture too large for the memory there is.
CamoStore::UploadFailure CamoStore::WhyItFailed(const MakeOutcome& outcome, const GpuPicture& picture) {
  if (outcome.table_full) return UploadFailure::TableFull;
  if (picture.blocks && !BlocksCanBeMade(picture.format)) return UploadFailure::BlocksRefused;
  return UploadFailure::PictureRefused;
}

// The textures made so far are given back, then what to do next depends on why it failed.
void CamoStore::AbandonUpload(UploadFailure failure, uint32_t failed_side) {
  GiveBack(upload_->made);
  const std::string id = std::move(upload_->id);
  upload_.reset();
  switch (failure) {
    case UploadFailure::TableFull:
      // Tried again once a camo is given back, or after the next level.
      no_room_.insert(id);
      if (!said_no_room_) log_("the renderer has no room for more textures; " + id + " shows once there is");
      said_no_room_ = true;
      break;
    case UploadFailure::BlocksRefused:
      // This camo is prepared again as plain pixels when it is next worn.
      BlocksWereRefused();
      break;
    case UploadFailure::PictureRefused:
      // Most likely the video memory is short for a picture this large: the camo is prepared again at half the
      // size when it is next worn, and smaller still if that fails too. Only a one-pixel picture is given up on.
      if (failed_side > 1) {
        smaller_side_[id] = failed_side / 2;
        log_(id + ": the renderer couldn't make a texture " + std::to_string(failed_side) +
             " pixels a side; trying " + std::to_string(failed_side / 2));
      } else {
        refused_.insert(id);
        ++counts_.refused;
        log_(id + ".c3camo is not used: the renderer couldn't make its texture");
      }
      break;
  }
}

uint64_t CamoStore::UnwornBytes() const {
  uint64_t total = 0;
  for (const auto& [id, camo] : live_)
    if (!WornLately(camo)) total += camo.bytes;
  return total;
}

void CamoStore::GiveBackUnwornPastCache(uint64_t cache_bytes) {
  for (;;) {
    uint64_t unworn_bytes = 0;
    auto longest_unworn = live_.end();
    for (auto camo = live_.begin(); camo != live_.end(); ++camo) {
      if (WornLately(camo->second)) continue;
      unworn_bytes += camo->second.bytes;
      const bool older = longest_unworn == live_.end() ||
                         camo->second.last_worn_frame < longest_unworn->second.last_worn_frame;
      if (older) longest_unworn = camo;
    }
    if (longest_unworn == live_.end() || unworn_bytes <= cache_bytes) return;
    log_(longest_unworn->first + " given back: nothing wears it and the cache for unworn pictures is full");
    GiveBack(longest_unworn->second);
    live_.erase(longest_unworn);
    ++counts_.given_back;
    no_room_.clear();   // room was made: camos that found none may try again
    said_no_room_ = false;
  }
}

void CamoStore::GiveBack(const LiveCamo& camo) {
  for (size_t place = 0; place < camo.maps.size(); ++place)
    if (const uint32_t texture = camo.maps.At(place)) maker_->Free(texture);
}

void CamoStore::GiveBackEverything() {
  if (upload_) GiveBack(upload_->made);
  upload_.reset();
  for (const auto& [id, camo] : live_) GiveBack(camo);
  live_.clear();
  reader_.DropEverything();
  asked_.clear();
  no_room_.clear();
  said_no_room_ = false;
}

// The renderer's numbers are gone already, so nothing is given back here.
void CamoStore::Forget() {
  live_.clear();
  upload_.reset();
  reader_.DropEverything();
  asked_.clear();
  worn_.clear();
  worn_last_frame_.clear();
  no_room_.clear();
  said_no_room_ = false;
}

void CamoStore::Publish() {
  counts_.waiting = uint32_t(asked_.size() + (upload_ ? 1 : 0));
  counts_.live_bytes = 0;
  for (const auto& [id, camo] : live_) counts_.live_bytes += camo.bytes;
  std::lock_guard<std::mutex> lock(published_guard_);
  published_counts_ = counts_;
}

// The GPU doesn't take blocks after all: every picture is prepared as plain pixels from now on (the reading thread
// decodes it), and the camos already made from blocks are made again at the next frame.
void CamoStore::BlocksWereRefused() {
  if (!blocks_refused_) log_("the GPU refused a block texture; pictures are decoded on the CPU from now on");
  blocks_refused_ = true;
}

StoreCounts CamoStore::counts() {
  std::lock_guard<std::mutex> lock(published_guard_);
  return published_counts_;
}

}  // namespace cod3::camo
