// ngl_side/records/text_answers.inc: class TextAnswers, what a text in the game's memory says, worked out once.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {

// A fingerprint of the 32 bytes from text's word on (Readable wants a word's address).
uint32_t TextCheck(uint8_t* base, uint32_t text) {
  uint32_t check = text;
  for (uint32_t at = text & ~3u, k = 0; k < 32; k += 4) {
    if (!Readable(at + k)) break;
    check = check * 0x9E3779B1u ^ g::ReadU32(base, at + k);
  }
  return check;
}

// side208: the names of the level's textures and samplers say what they are for. Reading and lowercasing them for
// every draw of every frame took 28-37 % of ngl_side's time (side199), so an answer is kept for its owner (a texture
// or a sampler parameter), with the fingerprint of the text it came from: an address that the next level uses again
// has another text, and is worked out again. For the drawing threads: each thread keeps its own.
template <typename Answer>
class TextAnswers {
 public:
  template <typename WorkOut>
  Answer Of(uint8_t* base, uint32_t owner, uint32_t text, WorkOut&& work_out) {
    if (const Answer* known = this_frame_.Find(owner)) return *known;
    const Answer answer = Checked(base, owner, text, std::forward<WorkOut>(work_out));
    this_frame_.Keep(owner, answer);
    return answer;
  }

 private:
  static constexpr size_t kMostKept = 65536;
  struct Kept {
    uint32_t check;
    Answer answer;
  };

  template <typename WorkOut>
  Answer Checked(uint8_t* base, uint32_t owner, uint32_t text, WorkOut&& work_out) {
    const uint32_t check = Pointer(text) && Readable(text) ? TextCheck(base, text) : 0;
    const auto found = kept_.find(owner);
    if (found != kept_.end() && found->second.check == check) return found->second.answer;
    const Answer answer = work_out();
    if (kept_.size() > kMostKept) kept_.clear();
    kept_[owner] = {check, answer};
    return answer;
  }

  FrameAnswers<uint32_t, Answer> this_frame_;  // the texts don't change while a frame's solids are made
  std::unordered_map<uint32_t, Kept> kept_;
};

}  // namespace
}  // namespace cod3::ngl_side
