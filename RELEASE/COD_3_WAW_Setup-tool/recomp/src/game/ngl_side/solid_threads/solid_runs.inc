// ngl_side/solid_threads/solid_runs.inc: class SolidRuns, a frame's solids made on one thread or shared out.
// Not compiled on its own: ngl_side.cpp includes it between its parts (see README.md).

namespace cod3::ngl_side {
namespace {
#if defined(COD3_NGL_VK)

// Makes the census's solids `from` to `to` - 1 into draws, in the list's order (22_solid_draws.inc).
void MakeSolids(const SolidFrame& in, const SolidOutput& out, size_t from, size_t to);

// Making the draws of a frame's solids was the longest part of a split-screen frame: with four players some 4000 of
// them, 7 microseconds each, one after another on one thread. Here the list is cut into parts of neighbouring solids,
// several threads make them side by side, and the parts are joined in the list's order. The draws come out the same as
// from one thread, whatever the number of players, threads or parts (cod3_debug_solid_threads_check compares them).
class SolidRuns {
 public:
  void Make(const SolidFrame& in, std::vector<ngl_vk_mesh_draw>& draws, DrawNotes& notes, Reasons& left_out) {
    ClearHeldWater();
    const int threads = ThreadsFor(in);
    if (threads < 2) {
      MakeOnOneThread(in, draws, notes, left_out);
      return;
    }
    const int32_t check_every = REXCVAR_GET(cod3_debug_solid_threads_check);
    if (check_every > 0 && in.frame % static_cast<uint64_t>(check_every) == 0) {
      MakeBothWays(in, threads, draws, notes);
    } else {
      MakeOnThreads(in, threads, draws, notes);
    }
  }

  // Calls work(0) to work(count - 1), each once, on the threads that make the solids. For the drawing thread's other
  // work, between its makings.
  template <typename Work>
  static void SideBySide(size_t count, Work&& work) {
    const int threads = ThreadsAsked();
    const size_t parts = std::min<size_t>(count, static_cast<size_t>(threads) * kPartsPerThread);
    if (threads < 2 || parts < 2) {
      for (size_t number = 0; number < count; ++number) work(number);
      return;
    }
    Workers(threads - 1).Run(threads, parts, [&](size_t part) {
      for (size_t number = count * part / parts; number < count * (part + 1) / parts; ++number) work(number);
    });
  }

#if defined(NGL_VK_COD3_WATER)
  // rn86b: the water held back from the last Make, to be drawn after all other solids.
  const std::vector<LateWater>& held_water() const { return held_water_; }
#endif

 private:
  static constexpr size_t kFewestSolids = 32;   // a part smaller than this costs more to hand out than it saves
  static constexpr size_t kPartsPerThread = 4;  // so that a thread with an easy part takes another one

  // One part of the list, made on its own.
  struct OwnPart {
    std::vector<ngl_vk_mesh_draw> draws;
    DrawNotes notes;
    SolidPart rest;
    LentCubes::Pair lent_before;  // the cubes lent by the parts before it: last frame's, this frame's guess
  };

  static int ThreadsFor(const SolidFrame& in) {
    return in.census->solids.size() < 2 * kFewestSolids || NeedsOneThread(in) ? 1 : ThreadsAsked();
  }
  static int ThreadsAsked() {
    const int32_t asked = REXCVAR_GET(cod3_native_solid_threads);
    return asked > 0 ? std::min<int>(asked, SolidWorkers::kMostThreads) : SolidWorkers::ThreadsForThisPc();
  }

  // The debug logs below follow the draws in their order or keep tables of their own; and the lights kept from the
  // game's render job ("old") depend on the solids before. Frames with any of them are made on one thread.
  static bool NeedsOneThread(const SolidFrame& in) {
    return !in.from_game || !g_quiet || g_live_shot || in.flicker_log || in.laps_on || primcensus::On() ||
           fadewire::Any() || tr8::dual::On() || tr8::n1::On() || tr8::cube::On() || REXCVAR_GET(cod3_debug_ngl_side) ||
           REXCVAR_GET(cod3_debug_ngl_side_shadow_game) || REXCVAR_GET(cod3_debug_sway_trace) != 0 ||
           REXCVAR_GET(cod3_debug_sway_continuity) || REXCVAR_GET(cod3_debug_corona_trace) ||
           REXCVAR_GET(cod3_debug_ngl_side_decal_trace) > 0 || REXCVAR_GET(cod3_debug_ngl_side_texture_census) ||
           REXCVAR_GET(cod3_debug_ngl_side_alpha_census) || REXCVAR_GET(cod3_debug_ngl_side_fallback_log) ||
           REXCVAR_GET(cod3_debug_pass_values_parity) > 0;
  }

  void MakeOnOneThread(const SolidFrame& in, std::vector<ngl_vk_mesh_draw>& draws, DrawNotes& notes,
                       Reasons& left_out) {
    const SolidRunScope making(SolidRunScope::NewMaking());
    whole_.Start(g_sun, lent_);
    MakeSolids(in, {draws, notes, left_out, whole_}, 0, in.census->solids.size());
    whole_.HandOver(0, draws.size());
    HoldWater(whole_);
    lent_ = whole_.cubes.After(lent_);
  }

  void MakeOnThreads(const SolidFrame& in, int threads, std::vector<ngl_vk_mesh_draw>& draws, DrawNotes& notes) {
    const size_t solids = in.census->solids.size();
    const size_t parts = std::clamp<size_t>(solids / kFewestSolids, 1, threads * kPartsPerThread);
    while (parts_.size() < parts) parts_.emplace_back().lent_before = lent_;
    const uint64_t making = SolidRunScope::NewMaking();
    const auto make = [&](size_t number, LentCubes::Pair lent) {
      const SolidRunScope scope(making);
      OwnPart& part = parts_[number];
      Reasons not_counted(false);
      part.draws.clear();
      part.notes.Clear();
      part.rest.Start(g_sun, lent);
      MakeSolids(in, {part.draws, part.notes, not_counted, part.rest}, solids * number / parts,
                 solids * (number + 1) / parts);
      part.notes.ForgetFrom(part.draws.size());
    };
    Workers(threads - 1).Run(threads, parts, [&](size_t number) { make(number, parts_[number].lent_before); });
    for (size_t number = 0; number < parts; ++number) {
      OwnPart& part = parts_[number];
      if (part.rest.cubes.StartMattered(lent_)) {  // a cube was borrowed that this frame's surfaces don't lend
        make(number, lent_);
        ++made_again_;
      }
      part.lent_before = lent_;
      lent_ = part.rest.cubes.After(lent_);
      if (draws.size() < kMaxDraws) Join(part, draws, notes);  // (full: the solids after it are left out, as always)
    }
  }

  void Join(const OwnPart& part, std::vector<ngl_vk_mesh_draw>& draws, DrawNotes& notes) {
    const size_t before = draws.size();
    const size_t taken = std::min<size_t>(part.draws.size(), kMaxDraws - before);
    draws.insert(draws.end(), part.draws.begin(), part.draws.begin() + static_cast<std::ptrdiff_t>(taken));
    notes.Join(part.notes, before, taken);
    part.rest.HandOver(before, draws.size());
    HoldWater(part.rest);
  }

  // cod3_debug_solid_threads_check: the frame's draws on several threads, as they are shown, then again on one, and
  // both compared. The second making is handed to nobody.
  void MakeBothWays(const SolidFrame& in, int threads, std::vector<ngl_vk_mesh_draw>& draws, DrawNotes& notes) {
    using Clock = std::chrono::steady_clock;
    const size_t first = draws.size();
    std::vector<ngl_vk_mesh_draw> again_draws(draws);
    DrawNotes again_notes(notes);
    Reasons not_counted(false);
    SolidPart again;
    again.Start(g_sun, lent_);
    const auto start = Clock::now();
    MakeOnThreads(in, threads, draws, notes);
    const auto middle = Clock::now();
    {
      const SolidRunScope making(SolidRunScope::NewMaking());
      MakeSolids(in, {again_draws, again_notes, not_counted, again}, 0, in.census->solids.size());
    }
    const auto end = Clock::now();
    check_.Compare(in.frame, draws, again_draws, first);
    other_notes_ += !(notes == again_notes);
    other_tails_ += again.tail_spans != g_tail_spans;
#if defined(NGL_VK_COD3_WATER)
    other_water_ += again.late_water.size() != held_water_.size();
#endif
    ++timed_;
    threads_ms_ += std::chrono::duration<double, std::milli>(middle - start).count();
    one_ms_ += std::chrono::duration<double, std::milli>(end - middle).count();
    if (!check_.Report()) return;
    REXLOG_INFO("cod3: solid threads check: frames with other notes {}, other tails {}, other held water {}; "
                "{} solids, {} threads {:.2f} ms, one thread {:.2f} ms a frame; parts made again for a lent cube {}",
                other_notes_, other_tails_, other_water_, in.census->solids.size(), threads, threads_ms_ / timed_,
                one_ms_ / timed_, made_again_);
    timed_ = 0;
    threads_ms_ = one_ms_ = 0.0;
  }

  void ClearHeldWater() {
#if defined(NGL_VK_COD3_WATER)
    held_water_.clear();
#endif
  }
  void HoldWater([[maybe_unused]] const SolidPart& part) {
#if defined(NGL_VK_COD3_WATER)
    held_water_.insert(held_water_.end(), part.late_water.begin(), part.late_water.end());
#endif
  }

  // The helpers, started at the first frame that shares its solids. They sleep between frames and are never ended:
  // the program's end takes them with it, so nothing here may be freed while they stand by.
  static SolidWorkers& Workers(int helpers) {
    static SolidWorkers* const workers = new SolidWorkers;
    workers->HaveAtLeast(helpers);
    return *workers;
  }

  std::vector<OwnPart> parts_;
  SolidPart whole_;        // the whole list's, made on one thread
  LentCubes::Pair lent_;   // the cubes the surfaces so far have lent
  uint64_t made_again_ = 0;
#if defined(NGL_VK_COD3_WATER)
  std::vector<LateWater> held_water_;
#endif
  DrawListCheck check_{"solid threads check", "on several threads", "on one"};
  uint64_t other_notes_ = 0, other_tails_ = 0, other_water_ = 0, timed_ = 0;
  double threads_ms_ = 0.0, one_ms_ = 0.0;
};
SolidRuns g_solid_runs;

#endif  // COD3_NGL_VK
}  // namespace
}  // namespace cod3::ngl_side
