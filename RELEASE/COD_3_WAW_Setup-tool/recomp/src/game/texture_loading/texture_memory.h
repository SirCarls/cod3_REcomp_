// The one limit on graphics memory for textures that can be given back and loaded again: HD copies, gun camos and
// glove skins. It only counts and chooses; the caller makes and frees the textures. Drawing thread only.
#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace texture_loading {

using HoldId = uint64_t;  // never 0, never used twice

// Keeps count of the graphics memory that such textures take, and says which to give back when it is full.
class TextureMemory {
 public:
  // frames_in_flight: how many frames the graphics card may still be drawing. What they use is never given back.
  explicit TextureMemory(uint64_t frames_in_flight) : frames_in_flight_(frames_in_flight) {}

  // Graphics memory free for these textures: the card's own budget where Vulkan reports it, less a margin.
  void SetLimit(uint64_t bytes) { limit_ = bytes; }
  void BeginFrame() { ++frame_; }

  // Would `bytes` more stay within the limit? For loading ahead of need: the caller asks before requesting, and adds
  // up what it has requested but does not hold yet.
  // A texture larger than the whole limit never fits, so it is never loaded ahead. One that is being drawn is loaded
  // whatever Fits says: once held, everything unused is named to be given back, until it is the only one left. The
  // limit stays exceeded for as long as it is used.
  bool Fits(uint64_t bytes) const { return bytes <= limit_ && held_bytes_ <= limit_ - bytes; }

  // The same if everything that isn't in use were given back: whether loading it for a draw makes room, and doesn't
  // push out what the same picture shows.
  bool FitsWithoutUnused(uint64_t bytes) const;

  // Textures made by the renderer that belong together: held, used and given back as one. A texture that the
  // renderer refused is not held and counts nowhere.
  HoldId Hold(std::vector<uint32_t> textures, uint64_t bytes);
  void Used(HoldId id);  // drawn in this frame

  // Over the limit: the one unused for the longest, or none if all are in use. It stays counted, and is named again,
  // until Released.
  std::optional<HoldId> LongestUnusedOverLimit() const;
  const std::vector<uint32_t>& Textures(HoldId id) const;  // empty: not held
  void Released(HoldId id);

  // A level change, when the renderer drops every texture by itself. Beside TextureLoader::CancelEverything.
  void ForgetEverything();

  uint64_t held_bytes() const { return held_bytes_; }

 private:
  struct Held {
    std::vector<uint32_t> textures;
    uint64_t bytes = 0;
    uint64_t last_used_frame = 0;
  };
  bool InUse(const Held& held) const { return held.last_used_frame + frames_in_flight_ >= frame_; }

  const uint64_t frames_in_flight_;
  std::unordered_map<HoldId, Held> held_;
  HoldId last_id_ = 0;
  uint64_t limit_ = 0, held_bytes_ = 0, frame_ = 0;
};

}  // namespace texture_loading
