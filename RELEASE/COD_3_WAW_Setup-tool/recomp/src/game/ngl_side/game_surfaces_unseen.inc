// ngl_side/game_surfaces_unseen.inc: part of ngl_side.cpp, which includes it after the numbered parts.
// Whether the game's own draws of its surfaces have any reader left (game/surface_passes.h leaves them out then).

REXCVAR_DEFINE_BOOL(cod3_native_skip_surface_passes, true, "cod3/Display",
                    "With cod3_native_vulkan, leave out the lights and shader values that the game works out for its "
                    "own drawing, which nothing shows in native mode (the default; off: made and thrown away, for a "
                    "check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DECLARE(int32_t, cod3_debug_model_light_parity);
REXCVAR_DECLARE(int32_t, cod3_debug_pass_values_parity);

namespace cod3::ngl_side {
namespace {

// The checks that compare the native side with the game's own draws need those draws made.
bool GameDrawsAreChecked() {
  return REXCVAR_GET(cod3_debug_host_draws) || REXCVAR_GET(cod3_debug_ngl_side) ||
         REXCVAR_GET(cod3_debug_model_light_parity) > 0 || REXCVAR_GET(cod3_debug_pass_values_parity) > 0 ||
#if defined(COD3_NGL_VK)
         flash6::On() || tr8::dual::On() ||
#endif
         cod3::compare::Wanted();
}

}  // namespace

bool GameSurfacesUnseen() {
  return g_native.load(std::memory_order_relaxed) && REXCVAR_GET(cod3_native_skip_surface_passes) &&
         REXCVAR_GET(cod3_native_skip_game_draws) && ModelLightFromGame() && !GameDrawsAreChecked();
}

}  // namespace cod3::ngl_side
