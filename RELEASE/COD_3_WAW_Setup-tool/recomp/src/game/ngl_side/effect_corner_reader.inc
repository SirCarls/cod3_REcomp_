// ngl_side/effect_corner_reader.inc: part of ngl_side.cpp, which includes it before the effects' own part.
// The corners of an effect draw as the game wrote them into its vertex buffer.

namespace cod3::ngl_side {
namespace {

// Turns each corner's words into the PC's byte order once.
class EffectCornerReader {
 public:
  static constexpr uint32_t kWords = 12;  // of one corner
  static constexpr uint32_t kBytes = 4 * kWords;
  static constexpr uint32_t kColorWord = 3;

  // The bytes of the draw's corners, one after another; swapped: they lie in the console's order.
  EffectCornerReader(const uint8_t* corners, bool swapped) : first_(corners), swapped_(swapped) {}

  void Read(uint32_t corner) {
    std::memcpy(words_, first_ + size_t{kBytes} * corner, sizeof words_);
    if (!swapped_) return;
    for (uint32_t& word : words_) word = __builtin_bswap32(word);
  }
  float Number(uint32_t word) const { return std::bit_cast<float>(words_[word]); }
  uint32_t Color() const { return words_[kColorWord]; }

 private:
  const uint8_t* first_;
  bool swapped_;
  uint32_t words_[kWords] = {};
};

}  // namespace
}  // namespace cod3::ngl_side
