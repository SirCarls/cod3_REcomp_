// ngl_side/solid_threads/solid_part.inc: what the making of a frame's solids is given and what it leaves.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// What all solids of a frame are made from. Filled before the first one and only read while they are made, so several
// threads may work from it.
struct SolidFrame {
  uint8_t* base = nullptr;
  uint64_t frame = 0;
  const Census* census = nullptr;
  SceneCameras* cameras = nullptr;
  size_t first_draw = 0;     // the list's length before the solids (the sky's draws)
  bool from_game = false;    // cod3_ngl_model_light "game"
  bool common_sun = false;   // a draw whose node has no sun takes the frame's common one (rn57k)
  bool flicker_log = false;  // cod3_debug_ngl_side_flicker
  bool debug_log = false;    // cod3_debug_ngl_side
  bool trace2_on = false;    // cod3_debug_flicker_trace2
  bool blended_only = false;  // cod3_debug_ngl_side_unlit_blended_only (rn57j)
  bool laps_on = false;       // cod3_debug_ngl_side_solid_laps (rn73b)
  // The places of the game's own sun shadow casters; null: every lit draw casts (cod3_native_game_casters off).
  const std::unordered_set<CasterPlace, CasterPlaceHash>* caster_places = nullptr;
};

// What a run of neighbouring solids leaves beside its draws and their notes. Numbers of draws in here count from the
// list the run was made into.
class SolidPart {
 public:
#if defined(NGL_VK_COD3_WATER)
  std::vector<LateWater> late_water;  // rn86b: water, drawn after all other solids
#endif
  std::vector<TailSpan> tail_spans;   // oldclasses batch 11: the draws of a water scene's nodes, for TailDraws
  float decal_pull = 0.0f;            // stlo patch17: how far the decal list is pulled toward the eye (0: no decals)
  std::vector<size_t> decal_forward;  // and its draws in a scene whose depth runs forward
  SunsSeen suns;
  LentCubes cubes;

  // Ready for a run that finds these cubes lent by the surfaces before it. The room is kept.
  void Start(const Sun& last_sun, LentCubes::Pair lent) {
#if defined(NGL_VK_COD3_WATER)
    late_water.clear();
#endif
    tail_spans.clear();
    decal_pull = 0.0f;
    decal_forward.clear();
    suns = SunsSeen(last_sun);
    cubes = LentCubes(lent);
  }

  // Gives the frame everything but the draws, the held water and the cubes. moved: how many draws came to stand in
  // front of this part's; end: where the frame's list ends now (a full list takes only the first of a part's draws).
  void HandOver(size_t moved, size_t end) const {
    for (TailSpan span : tail_spans) {
      span.from += moved;
      span.to = std::min(span.to + moved, end);
      if (span.from < span.to) g_tail_spans.push_back(span);
    }
    if (decal_pull != 0.0f) decaldepth::t_pull = decal_pull;
    for (const size_t draw : decal_forward) decaldepth::t_forward.push_back(draw + moved);
    suns.HandOver();
  }
};

// Where a run of solids puts what it makes.
struct SolidOutput {
  std::vector<ngl_vk_mesh_draw>& draws;
  DrawNotes& notes;
  Reasons& left_out;
  SolidPart& part;
};

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
