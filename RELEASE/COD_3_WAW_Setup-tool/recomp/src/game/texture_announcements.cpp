// cod3 - hears which textures the game has just loaded, and which it is about to give back.
//
// A pack of the game's (a level's, or an area's inside a level) is a list of assets. When the pack is in memory, the
// game calls one function for each texture in it (AssetLoad_TEX or AssetLoad_TEX_2, by the kind of pack), and before
// the pack goes, one for each again (AssetUnload_TEX, AssetUnload_TEX_2). None of them is
// given the texture itself: each looks it up by its name first. So that lookup's answer is taken, but only while one
// of these functions runs, since the rest of the game looks textures up too.
#include <cstdint>

#include <rex/hook.h>

#include "game/ngl_side.h"
#include "game/program.h"

namespace {

// Takes the first texture that is looked up on this thread while it lives.
class LookupListener {
 public:
  LookupListener() : outer_(Current()) { Current() = this; }
  ~LookupListener() { Current() = outer_; }
  LookupListener(const LookupListener&) = delete;
  LookupListener& operator=(const LookupListener&) = delete;

  uint32_t texture() const { return texture_; }  // 0: none was found

  static void Found(uint32_t texture) {
    LookupListener* const listener = Current();
    if (!listener || listener->heard_) return;
    listener->heard_ = true;
    listener->texture_ = texture;
  }

 private:
  static LookupListener*& Current() {
    static thread_local LookupListener* current = nullptr;
    return current;
  }

  LookupListener* const outer_;
  uint32_t texture_ = 0;
  bool heard_ = false;
};

using GameFunction = void (*)(PPCContext& ctx, uint8_t* base);

// The texture's record and its pixels are complete once the game's own function has run.
void Load(GameFunction original, PPCContext& ctx, uint8_t* base) {
  const LookupListener listener;
  original(ctx, base);
  if (listener.texture()) cod3::ngl_side::OnTextureArrived(base, listener.texture());
}

void Unload(GameFunction original, PPCContext& ctx, uint8_t* base) {
  const LookupListener listener;
  original(ctx, base);
  if (listener.texture()) cod3::ngl_side::OnTextureLeaves(listener.texture());
}

}  // namespace

// The lookup of a texture by its name: campaign 0x82128730, cod3mp 0x82140490.
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_82140490);
REX_HOOK_RAW(sub_82140490) {
  __imp__sub_82140490(ctx, base);
  LookupListener::Found(ctx.r3.u32);
}
#else
REX_EXTERN(__imp__sub_82128730);
REX_HOOK_RAW(sub_82128730) {
  __imp__sub_82128730(ctx, base);
  LookupListener::Found(ctx.r3.u32);
}
#endif

REX_EXTERN(__imp__AssetLoad_TEX);
REX_HOOK_RAW(AssetLoad_TEX) { Load(__imp__AssetLoad_TEX, ctx, base); }

REX_EXTERN(__imp__AssetUnload_TEX);
REX_HOOK_RAW(AssetUnload_TEX) { Unload(__imp__AssetUnload_TEX, ctx, base); }

REX_EXTERN(__imp__AssetLoad_TEX_2);
REX_HOOK_RAW(AssetLoad_TEX_2) { Load(__imp__AssetLoad_TEX_2, ctx, base); }

REX_EXTERN(__imp__AssetUnload_TEX_2);
REX_HOOK_RAW(AssetUnload_TEX_2) { Unload(__imp__AssetUnload_TEX_2, ctx, base); }
