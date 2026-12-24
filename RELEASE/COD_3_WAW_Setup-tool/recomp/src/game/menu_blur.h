// cod3 - the blurred picture behind an open menu, in the campaign and in multiplayer.
//
// The game keeps two words for each player's view: a step and a strength. An open menu sets them on the main thread each
// time it updates ("blur, strength 1"). The render job reads them when it ends that view's scene, draws the blur (post
// effect 10) and sets both back to 0.
//
// The job of one frame runs while the main thread already builds the next one. On the console both met at the same two
// words, and here a job that got to a view late set the strength back to 0 after the menu had set it for the next frame:
// that frame showed the view sharp and brighter, one flash. The more players share the screen, the longer the job takes
// and the more often it was late.
//
// So each side has its own words now. The game's words belong to the main thread alone. At each list send, with the last
// job done and the next one not queued yet, GiveToNextJob copies them for the job, which reads and changes only its copy.
#pragma once

#include <array>
#include <cstdint>

struct PPCContext;

namespace cod3 {

// Hands the blur behind open menus from the main thread to the render job, one list at a time, and draws it there.
class MenuBlur {
 public:
  static MenuBlur& Shared();

  // Main thread, at the list send: the last list's job is done and this list's isn't queued. Takes back what the last job
  // did (a fade's progress) and gives this list's job its blurs.
  void GiveToNextJob(uint8_t* base);

  // The render job, at the end of a view's scene: draws that view's blur as the game does (campaign 0x82420DE8, cod3mp
  // 0x8242F390). The views' scenes can end on several threads at once, each with its own view.
  void DrawAtSceneEnd(PPCContext& ctx, uint8_t* base, uint32_t view);

 private:
#if defined(COD3_MP)
  static constexpr uint32_t kViews = 4;
#else
  static constexpr uint32_t kViews = 1;
#endif

  // The game's own steps.
  enum Step : uint32_t {
    kNone = 0,
    kFadeStarts = 1,
    kFading = 2,
    kFaded = 3,
    kThisFrame = 4,  // an open menu: full blur for the next frame drawn, then none
  };

  struct Blur {
    uint32_t step = kNone;
    float strength = 0.0f;
    bool operator==(const Blur&) const = default;
  };

  static Blur ReadGameWords(uint8_t* base, uint32_t view);
  static void WriteGameWords(uint8_t* base, uint32_t view, const Blur& blur);
  static void Queue(PPCContext& ctx, uint8_t* base, float strength);
  void FadeFurther(uint8_t* base, Blur& blur) const;
#if !defined(COD3_MP)
  static bool FollowPlayersDeath(PPCContext& ctx, uint8_t* base, Blur& blur);
#endif

  std::array<Blur, kViews> job_{};         // the job's own words
  std::array<Blur, kViews> left_{};        // what the last send left in the game's words
  float frame_seconds_ = 0.0f;             // how long the list's frame lasts, for the fade
};

}  // namespace cod3
