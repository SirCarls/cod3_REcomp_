// ngl_side/30_resource_forgetting_and_worker.inc: part 30 of 33 of ngl_side.cpp, 814 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

std::atomic<uint64_t> g_worker_wait_ns{0};  // side212: how long the game's main thread waited for the worker
// [rexglue-native thread2] 2026-12-01 stuck0fix (AUDIT32 S1): set by OnLevelExit, so the next list send drops the list
// cod3_native_drawn_list holds (its nodes are the old level's); and whether a native frame was built since the last
// fence (LiveFrame sets it), so back-to-back exits (SV_Map_f, then its SV_SpawnServer) forget once.
std::atomic<bool> g_drop_held_list{false};
std::atomic<bool> g_frame_since_exit_fence{true};

#if defined(COD3_NGL_VK)
// side230 [acct2-bro] 2026-11-08: forget every ngl_vk texture and mesh and empty every cache that holds their numbers;
// what the next frame needs is made again from the game's memory. side228's block, moved here so a new level can use
// it too (ForgetIfNewLevel). On LiveFrame's thread, like every cache here.
void ForgetEverything() {
  ngl_vk_forget();
#if defined(NGL_VK_CAMO)
  cod3::ngl_camo::Forget();  // [acct2-bro] 2026-11-22 Camo lane: its texture numbers went with the rest
  cod3::ngl_gloves::Forget();  // [acct2-bro] 2026-11-23 Camo lane: the gloves
#endif
  HdPictures::Shared().ForgetEverything();
  g_textures.clear();
  g_texture_owner.clear();  // [acct2-bro] 2026-11-28 pools1128
  g_cube_textures.clear();  // [rexglue-native] rn34
  g_d3d_textures.clear();
  g_cut_out.clear();
  g_meshes.clear();
  g_second_meshes.clear();
  g_meshes_full = false;
  g_tree_meshes.clear();
  g_tree_sources.clear();  // [native1201] 2026-12-01 H2b
  g_sky_meshes.clear();
  g_sky_corners.clear();
  g_sky_indices.clear();
  g_sky_textures.clear();
  g_effect_textures.clear();
  g_effect_mesh = 0;
  g_impact_mesh = 0;  // impactmark
#if !defined(COD3_MP)
  g_tracer_mesh = 0;  // [clocksweep b3] 2026-12-08
#endif
  oldclasses::g_wheel_mesh = 0;  // oldclasses batch 5
  plain_mesh::CornersInOrder::Shared().Forget();
  g_rain_meshes.clear();  // rn16
  g_rain_textures.clear();
  g_sun = Sun();  // rn18: a level without a sun (The Mace) doesn't keep the one before's
  g_common_sun = Sun();  // rn57k: nor the common one
  g_common_sun_key = 0;
  g_sun_counts.clear();
  g_held_suns.clear();  // [acct2-bro] 2026-11-13 rn85a
  ForgetPassConstantNames();  // [rexglue-native thread2 helper] 2026-11-25 byname: a new level's shaders
  ForgetEffectNames();
  sun_drawn::Forget();   // [rexglue-native] 2026-11-23 rn117a v4
  ++g_forgets;
}

// [acct2-bro] 2026-11-28 pools1128: ngl_vk takes number id back for a new texture (cod3_native_texture_reuse; ngl_vk.h
// ngl_vk_set_texture_reuse), from inside an ngl_vk_texture* call (MakeTexture, CubeFor, the camo's): the cache here
// that hands it out forgets it, so that texture is made again (with a new number) the next time it is drawn. Only
// numbers named with UsedTexture are taken, never one named in the frame being built. No ngl_vk call from here.
void OnTextureReused(uint32_t id, void*) {
  ++g_pool_tally.reused;
  HdPictures::Shared().Gone(id);
  ForgetTexture(id);
}

// The cache that hands this number out forgets it.
void ForgetTexture(uint32_t id) {
  g_cut_out.erase(id);
  const auto owner = g_texture_owner.find(id);
  if (owner != g_texture_owner.end()) {
    const auto entry = g_textures.find(owner->second);
    if (entry != g_textures.end() && entry->second.id == id) g_textures.erase(entry);
    g_texture_owner.erase(owner);
    return;
  }
  for (auto it = g_cube_textures.begin(); it != g_cube_textures.end(); ++it) {
    if (it->second.id == id) {
      g_cube_textures.erase(it);
      return;
    }
  }
  for (std::unordered_map<uint64_t, uint32_t>* cache : {&g_sky_textures, &g_effect_textures, &g_rain_textures}) {
    for (auto it = cache->begin(); it != cache->end(); ++it) {
      if (it->second == id) {
        cache->erase(it);
        return;
      }
    }
  }
}

// A texture takes another's place in the cache that hands it out, from the next draw on; the other is given back.
// False when no cache holds it any more.
bool PutInPlaceOf(uint32_t stand_in, uint32_t texture) {
  uint32_t* place = nullptr;
  if (const auto owner = g_texture_owner.find(stand_in); owner != g_texture_owner.end()) {
    const auto entry = g_textures.find(owner->second);
    if (entry != g_textures.end() && entry->second.id == stand_in) {
      place = &entry->second.id;
      g_texture_owner[texture] = entry->first;
    }
  } else {
    for (std::unordered_map<uint64_t, uint32_t>* cache : {&g_sky_textures, &g_effect_textures, &g_rain_textures}) {
      for (auto& [key, id] : *cache) {
        if (id == stand_in) place = &id;
      }
    }
  }
  if (!place) return false;
  *place = texture;
  if (g_cut_out.count(stand_in)) g_cut_out.insert(texture);
  GiveTextureBack(stand_in);
  return true;
}

// [native1201] 2026-12-01 H2b: a targeted free. With Direct3D's bypass (d3d_bypass.cpp) the game's "unbind and idle"
// no longer waits, and the game frees a texture or a mesh's buffers right after it, also inside a level (streaming,
// menus). Instead of S1's whole drop (a slow frame, and a native object missing for a frame), only what was made
// from the freed memory is forgotten:
//  - NoteFreedResource / NoteFreedTexture (any thread: the game's frees) only note the freed guest memory;
//  - FreedApply (the main thread, the worker idle: after WaitForWorker, before a frame is posted) forgets every cache
//    entry made from it and gives its ngl_vk texture back (ngl_vk keeps the image two frames more, so a draw already
//    submitted is safe; meshes keep their ngl_vk room until the next full forget, as rn115d's shared numbers do).
// Every cache here keyed by guest memory, and the key part each freed kind is matched against (native1201
// C-bypass-v2/H2b/README.md has the proof that this is all of them):
//  - g_textures, g_cube_textures: the NGL texture (exact) or their fetch's base or mip page (TexturePage);
//  - g_d3d_textures: the Direct3D texture header (exact);
//  - g_sky_textures, g_effect_textures, g_rain_textures: TexturePage(base word) in the key's top half;
//  - g_meshes, g_second_meshes, g_sky_meshes (+ g_sky_corners, g_sky_indices): the vertex or index address in the key
//    inside a freed buffer's data (both made with GuestAddress, compared physical);
//  - g_tree_meshes: the vertex or index buffer header it was read from (g_tree_sources);
//  - g_skin_sources: its vertices inside a freed vertex buffer's data.
REXCVAR_DEFINE_BOOL(cod3_native_targeted_free, true, "cod3/Display",  // [native1201] 2026-12-01 H2b
                    "With cod3_native_vulkan, a texture or mesh the game frees during play forgets only what was made "
                    "from it (off: every native texture and mesh, as at a level exit; for a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

void WaitForWorker();  // [native1201] 2026-12-01 H2b (defined with the worker, below)

namespace freed {  // [native1201] 2026-12-01 H2b
struct Range {
  uint32_t lo = 0, hi = 0;  // [lo, hi), physical (or the moved pool's own addresses)
};
std::mutex g_mutex;  // the notes below: written by any thread that frees, taken by FreedApply
std::vector<uint32_t> g_ngl_textures, g_headers, g_pages;
std::vector<Range> g_buffers;
uint32_t g_fences = 0;            // unload fences since the last FreedApply (main thread)
std::string g_fence_why;          // the last one's reason
// what FreedApply forgot since the last list send, for the held list (cod3_native_drawn_list, FilterHeld): the objects
// (NGL textures, Direct3D headers) and the freed ranges (buffers' data, pack areas), sorted
struct Guard {
  std::vector<uint32_t> objects;
  std::vector<Range> ranges;
};
Guard g_guard;  // the main thread's
uint64_t g_applies = 0;           // FreedApply calls that found something (main thread)

uint32_t Physical(uint32_t address) {  // the same place, whichever view of physical memory the address is in
  return cod3::native_memory::InMovedPool(address) ? address : (address & 0x1FFFFFFFu);
}
bool InAny(const std::vector<Range>& sorted, uint32_t address) {
  const uint32_t a = Physical(address);
  auto it = std::upper_bound(sorted.begin(), sorted.end(), a, [](uint32_t v, const Range& r) { return v < r.lo; });
  return it != sorted.begin() && a < (--it)->hi;
}
bool Has(const std::vector<uint32_t>& sorted, uint32_t value) {
  return std::binary_search(sorted.begin(), sorted.end(), value);
}
}  // namespace freed

// The main thread, the worker idle (OnListSend after its WaitForWorker, OnUnloadFence): forgets what was made from the
// memory noted since the last call. Counted, and said in the log when an unload fence came before it.
// [native1201] 2026-12-01 H2b: a forgotten mesh's ngl_vk number given back (H2c's ngl_vk_mesh_free: its room is reused
// once no frame that may draw it is on the GPU, by ngl_vk's own fences). An ngl_vk without it keeps the room until the
// next full forget, as before H2b (no compaction here: nothing drops a mesh for a frame).
REXCVAR_DEFINE_BOOL(cod3_native_mesh_free, true, "cod3/Display",  // [native1201] 2026-12-01 H2b (review N8)
                    "With cod3_native_vulkan, a forgotten native mesh gives its room back to ngl_vk (off: the room "
                    "stays taken until the next full forget, as before; for a check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
void GiveMeshBack(uint32_t mesh) {
#if defined(NGL_VK_MESH_FREE)
  if (mesh && REXCVAR_GET(cod3_native_mesh_free)) ngl_vk_mesh_free(mesh);
#else
  (void)mesh;
#endif
}

bool FreedApply() {  // true when it forgot anything
  std::vector<uint32_t> ngl_textures, headers, pages;
  std::vector<freed::Range> buffers;
  {
    std::lock_guard<std::mutex> lock(freed::g_mutex);
    bool again_waiting;
    {
      std::lock_guard<std::mutex> again_lock(g_made_again_mutex);
      again_waiting = !g_made_again_numbers.empty();
    }
    if (freed::g_ngl_textures.empty() && freed::g_headers.empty() && freed::g_buffers.empty() &&
        freed::g_fences == 0 && !again_waiting)
      return false;
    ngl_textures.swap(freed::g_ngl_textures);
    headers.swap(freed::g_headers);
    pages.swap(freed::g_pages);
    buffers.swap(freed::g_buffers);
  }
  {  // N9: meshes made again since the last call (the worker idle now, so none of these is in a frame being built)
    std::vector<uint32_t> again;
    {
      std::lock_guard<std::mutex> lock(g_made_again_mutex);
      again.swap(g_made_again_numbers);
    }
    for (const uint32_t number : again) GiveMeshBack(number);
  }
  std::sort(ngl_textures.begin(), ngl_textures.end());
  std::sort(headers.begin(), headers.end());
  std::sort(pages.begin(), pages.end());
  std::sort(buffers.begin(), buffers.end(), [](const freed::Range& a, const freed::Range& b) { return a.lo < b.lo; });
  // overlapping ranges merged, so InAny's one look back is enough
  std::vector<freed::Range> merged;
  for (const freed::Range& r : buffers) {
    if (!merged.empty() && r.lo <= merged.back().hi) merged.back().hi = std::max(merged.back().hi, r.hi);
    else merged.push_back(r);
  }
  uint32_t textures = 0, meshes = 0, trees = 0, skins = 0;
  // a page counts as freed when it was noted, or when it lies in a freed range (the ranges a later note of whole pack
  // memory would add: README open item 1)
  const auto page_gone = [&](uint32_t page) { return freed::Has(pages, page) || freed::InAny(merged, page); };
  // a header or an NGL texture counts as freed when noted, or when it lies in a freed pack area (NoteFreedChunk: those
  // objects live in a pack's image area and go with it, not one by one)
  const auto object_gone = [&](const std::vector<uint32_t>& noted, uint32_t object) {
    return object && (freed::Has(noted, object) || freed::InAny(merged, object));
  };
  const auto texture_gone = [&](uint32_t key, const CachedTexture& c) {
    return object_gone(ngl_textures, key) ||
           (c.have_fetch && (page_gone(TexturePage(c.fetch[1])) || (c.fetch[5] && page_gone(TexturePage(c.fetch[5])))));
  };
  for (auto* cache : {&g_textures, &g_cube_textures}) {
    for (auto it = cache->begin(); it != cache->end();) {
      if (!texture_gone(it->first, it->second)) { ++it; continue; }
      GiveTextureBack(it->second.id);
      it = cache->erase(it);
      ++textures;
    }
  }
  for (auto it = g_d3d_textures.begin(); it != g_d3d_textures.end();) {
    if (!object_gone(headers, it->first)) { ++it; continue; }
    GiveTextureBack(it->second);
    it = g_d3d_textures.erase(it);
    ++textures;
  }
  for (auto* cache : {&g_sky_textures, &g_effect_textures, &g_rain_textures}) {
    for (auto it = cache->begin(); it != cache->end();) {
      if (!page_gone(static_cast<uint32_t>(it->first >> 32))) { ++it; continue; }
      GiveTextureBack(it->second);
      it = cache->erase(it);
      ++textures;
    }
  }
  const auto mesh_gone = [&](uint64_t key) {
    return freed::InAny(merged, static_cast<uint32_t>(key >> 32)) || freed::InAny(merged, static_cast<uint32_t>(key));
  };
  for (auto* cache : {&g_meshes, &g_second_meshes}) {
    for (auto it = cache->begin(); it != cache->end();) {
      if (!mesh_gone(it->first)) { ++it; continue; }
      GiveMeshBack(it->second.id);
      it = cache->erase(it);
      ++meshes;
    }
  }
  for (auto it = g_sky_meshes.begin(); it != g_sky_meshes.end();) {
    if (!mesh_gone(it->first)) { ++it; continue; }
    GiveMeshBack(it->second);
    g_sky_corners.erase(it->first);
    g_sky_indices.erase(it->first);
    it = g_sky_meshes.erase(it);
    ++meshes;
  }
  std::vector<uint32_t> tree_numbers;  // rn115d: one number may stand for several keys (a level's strip = level 0's)
  for (auto it = g_tree_sources.begin(); it != g_tree_sources.end();) {
    if (!object_gone(headers, it->second.vertex_header) && !object_gone(headers, it->second.index_header)) {
      ++it;
      continue;
    }
    const auto mesh = g_tree_meshes.find(it->first);
    if (mesh != g_tree_meshes.end()) {
      if (mesh->second) tree_numbers.push_back(mesh->second);
      g_tree_meshes.erase(mesh);
    }
    it = g_tree_sources.erase(it);
    ++trees;
  }
  if (!tree_numbers.empty()) {  // every other key naming a given-back number goes too, so none is drawn again
    std::sort(tree_numbers.begin(), tree_numbers.end());
    tree_numbers.erase(std::unique(tree_numbers.begin(), tree_numbers.end()), tree_numbers.end());
    for (auto it = g_tree_meshes.begin(); it != g_tree_meshes.end();) {
      if (!freed::Has(tree_numbers, it->second)) { ++it; continue; }
      g_tree_sources.erase(it->first);
      it = g_tree_meshes.erase(it);
      ++trees;
    }
    for (const uint32_t number : tree_numbers) GiveMeshBack(number);
  }
  {
    const std::lock_guard<std::mutex> lock(g_skin_source_mutex);
    for (auto it = g_skin_sources.begin(); it != g_skin_sources.end();) {
      if (!freed::InAny(merged, it->second->vertices)) { ++it; continue; }
      it = g_skin_sources.erase(it);
      ++skins;
    }
  }
  // for the held list taken before these frees (OnListSend, FilterHeld)
  freed::g_guard.objects.insert(freed::g_guard.objects.end(), ngl_textures.begin(), ngl_textures.end());
  freed::g_guard.objects.insert(freed::g_guard.objects.end(), headers.begin(), headers.end());
  std::sort(freed::g_guard.objects.begin(), freed::g_guard.objects.end());
  freed::g_guard.ranges.insert(freed::g_guard.ranges.end(), merged.begin(), merged.end());
  std::sort(freed::g_guard.ranges.begin(), freed::g_guard.ranges.end(),
            [](const freed::Range& a, const freed::Range& b) { return a.lo < b.lo; });
  {  // merged again, for InAny's one look back
    std::vector<freed::Range> again;
    for (const freed::Range& r : freed::g_guard.ranges) {
      if (!again.empty() && r.lo <= again.back().hi) again.back().hi = std::max(again.back().hi, r.hi);
      else again.push_back(r);
    }
    freed::g_guard.ranges.swap(again);
  }
  const uint32_t fences = freed::g_fences;
  freed::g_fences = 0;
  static std::atomic<uint64_t> total{0};
  total.fetch_add(textures + meshes + trees + skins, std::memory_order_relaxed);
  const bool forgot = textures + meshes + trees + skins != 0;
  if (fences || (forgot && ++freed::g_applies % 600 == 1)) {
    REXLOG_INFO("cod3: ngl side: targeted free{}: forgot {} textures, {} meshes, {} tree meshes, {} skin sources made "
                "from {} freed resources and {} NGL textures ({} forgotten so far)",
                fences ? " (" + freed::g_fence_why + ")" : std::string(), textures, meshes, trees, skins,
                headers.size(), ngl_textures.size(), total.load(std::memory_order_relaxed));
  }
  return forgot;
}

// [native1201] 2026-12-01 H2b, with cod3_native_drawn_list: the held list (taken at the send before, drawn one send
// later) loses only the entries made from memory freed since it was taken; the rest is drawn as it is. An entry goes
// when its node's own pointers (+0x0C object or tree record, +0x10 surface, +0x14 material, +0x18 shader state) or a
// quad's NGL texture name a freed object or lie in a freed range. Those are the memory the frame would read for it;
// the node itself is in the game's list memory, which stays until the frame after next (side212). Anything that still
// lives refers to freed memory only through such pointers of a past list: the game's own next frame, built after the
// free, names none of it (README H2b section F).
void FilterHeld(uint8_t* base, Taken& held, const freed::Guard& guard) {
  if (guard.objects.empty() && guard.ranges.empty()) return;
  const auto gone = [&](uint32_t word) {
    return word && (freed::Has(guard.objects, word) || freed::InAny(guard.ranges, word));
  };
  const auto node_gone = [&](const Solid& s) {
    const uint32_t last_pointer = s.NodeWithPass() ? kNodeShaderState : kNodeMaterial;
    for (uint32_t offset = kNodeObject; offset <= last_pointer; offset += 4)
      if (gone(g::ReadU32(base, s.node + offset))) return true;
    return false;
  };
  // review B4: a surface that lives on whose buffers were freed (a Release outside a pack): its two buffer words
  // (kSurfaceBuffers, as ReadGeometry reads them) against the freed headers and ranges
  const auto solid_gone = [&](const Solid& s) {
    if (node_gone(s)) return true;
    const uint32_t surface = g::ReadU32(base, s.node + kNodeSurface);
    if (!Pointer(surface)) return false;
    for (uint32_t k = 0; k < 2; ++k)
      if (gone(g::ReadU32(base, surface + kSurfaceBuffers + 0x10 * k))) return true;
    return false;
  };
  // and a tree whose part or leaf buffers were freed: the trees whose recorded buffer headers (g_tree_sources) are
  // in the guard, then each held tree node's tree (its record's +kTreeRecordTree) looked up there
  std::vector<uint32_t> trees_gone;
  for (const auto& [key, sources] : g_tree_sources)
    if (gone(sources.vertex_header) || gone(sources.index_header))
      trees_gone.push_back(static_cast<uint32_t>(key >> 32));
  std::sort(trees_gone.begin(), trees_gone.end());
  const auto tree_gone = [&](const Solid& t) {
    if (node_gone(t)) return true;
    const uint32_t record = g::ReadU32(base, t.node + 0x0C);
    if (!Pointer(record)) return false;
    const uint32_t tree = g::ReadU32(base, record + kTreeRecordTree);
    return gone(tree) || freed::Has(trees_gone, tree);
  };
  size_t dropped = 0;
  const auto drop = [&](std::vector<Solid>& list, auto&& test) {
    const size_t before = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), test), list.end());
    dropped += before - list.size();
  };
  drop(held.census.solids, solid_gone);
  drop(held.census.trees, tree_gone);
  drop(held.census.grass, node_gone);
  const size_t quads = held.quads.size();
  held.quads.erase(std::remove_if(held.quads.begin(), held.quads.end(),
                                  [&](const Quad& q) { return gone(q.texture); }),
                   held.quads.end());
  dropped += quads - held.quads.size();
  if (dropped)
    REXLOG_INFO("cod3: ngl side: targeted free: the held list loses {} entries made from freed memory", dropped);
}

#endif

// side228 [acct2-bro] 2026-11-08: with cod3_native_forget_level, before a frame is read: when ngl_vk is nearly out
// of room, forget every ngl_vk texture and mesh and empty every cache that holds their numbers; what the frame needs is
// made again from the game's memory (one slow frame, as at a level's start). Also a line every 600 frames with how many
// textures and meshes were made again at the same place (a new level's, or one the game keeps changing: watch for those).
// On LiveFrame's thread, like every cache here.
void ForgetIfFull() {
#if defined(COD3_NGL_VK)
  if (!REXCVAR_GET(cod3_native_forget_level)) return;
  static uint64_t checks = 0;
  uint32_t textures = 0, texture_room = 0, corners = 0, corner_room = 0;
  ngl_vk_room(&textures, &texture_room, &corners, &corner_room);
  if (++checks % 600 == 0 && (g_textures_made_again || g_meshes_made_again)) {
    REXLOG_INFO("cod3: ngl side: made again at the same place: {} textures, {} meshes; ngl_vk holds {} of {} "
                "textures, {} of {} corners",
                g_textures_made_again, g_meshes_made_again, textures, texture_room, corners, corner_room);
    g_textures_made_again = g_meshes_made_again = 0;
  }
  // [acct2-bro] 2026-11-28 pools1128: with cod3_native_texture_reuse the textures never need a start over (the one
  // drawn longest ago gives its number up; ngl_vk_room's count stays at the highest number given), so only the corners
  // and a mesh that didn't fit count; and that mesh starts everything over at most once every 600 checks (a level whose
  // meshes don't fit at all would otherwise start over every frame), its surfaces left out alone meanwhile
#if defined(NGL_VK_TEXTURE_FREE)
  const bool reuse = REXCVAR_GET(cod3_native_texture_reuse);
#else
  const bool reuse = false;
#endif
  static uint64_t last_mesh_forget = 0;
  const bool mesh_full = g_meshes_full && (last_mesh_forget == 0 || checks - last_mesh_forget >= 600);
#if defined(NGL_VK_MESH_FREE)
  // [native1201] 2026-12-01 H2b (review B3): with meshes given back (H2c), the room really held is what the pool has
  // taken minus what it has free again (its top never goes down); the top would start whole forgets above ~1.65 M
  if (REXCVAR_GET(cod3_native_mesh_free)) {
    ngl_vk_mesh_counts pool{};
    ngl_vk_mesh_pool(&pool);
    corners = static_cast<uint32_t>(pool.corner_top - std::min<uint64_t>(pool.free_corners, pool.corner_top));
  }
#endif
  const bool full = mesh_full || (!reuse && textures + 128 > texture_room) || corners > corner_room / 10 * 9;
  if (!full) return;
  if (mesh_full) last_mesh_forget = checks;
  REXLOG_INFO("cod3: ngl side: ngl_vk nearly full ({} of {} textures, {} of {} corners{}): every native texture and "
              "mesh is forgotten and made again as needed",
              textures, texture_room, corners, corner_room, g_meshes_full ? ", a mesh didn't fit" : "");
  ForgetEverything();
#endif
}

// [acct2-bro] 2026-11-28 pools1128 v3 (a cod3mp joining client forgets too, on the world's name its own renderer
// sees, not on the host's hook): the world's name as this instance holds it, the game's own mapname dvar, read here
// from the game's memory with no hook and no call into the game. Every console sets it itself: in cod3mp each console
// runs its own server and clients (docs/MP_PROTOCOL.md section 1; game/mp/session.cpp's top), so a joiner's own
// SV_SpawnServer sets it before its client loads that world; split screen's players share this one instance. The
// dvar list is walked as Engine::TakeSnapshot walks it (addresses.h: the campaign's or cod3mp's kCvarVars, and the
// cvar_t's kName, kString, kNext), at most once every 64 frames until it is found, and the cvar_t kept (the game
// never frees one). "" until then, or while its text doesn't read as a map's name.
std::string WorldName(uint8_t* base) {
#if defined(COD3_NGL_VK)
  static uint32_t var = 0, looks = 0;
  const auto text = [base](uint32_t at, uint32_t most) {  // the name at `at`, "" unless all of it reads as one
    std::string out;
    for (uint32_t k = 0; k < most; ++k) {
      if ((k == 0 || ((at + k) & 0xFFFu) == 0) && (at + k < 0x10000u || !MappedGuest(at + k))) return std::string();
      const char c = static_cast<char>(*g::At(base, at + k));
      if (c == 0) return out;
      if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '/' && c != '.')
        return std::string();
      out += c;
    }
    return std::string();  // no end within `most`
  };
  if (!var) {
    if (looks++ % 64 != 0) return std::string();
    uint32_t v = MappedGuest(cod3::addr::kCvarVars) ? g::ReadU32(base, cod3::addr::kCvarVars) : 0;
    for (int guard = 0; v && guard < 4096; ++guard) {
      if (!Pointer(v) || !MappedGuest(v) || !MappedGuest(v + cod3::addr::cvar::kNext)) break;
      if (text(g::ReadU32(base, v + cod3::addr::cvar::kName), 16) == "mapname") {
        var = v;
        REXLOG_INFO("cod3: ngl side: the world's name is read from the mapname dvar at {:08X}", v);
        break;
      }
      v = g::ReadU32(base, v + cod3::addr::cvar::kNext);
    }
    if (!var) return std::string();
  }
  if (!MappedGuest(var + cod3::addr::cvar::kString)) return std::string();
  return text(g::ReadU32(base, var + cod3::addr::cvar::kString), 64);
#else
  (void)base;
  return std::string();
#endif
}

// side230 [acct2-bro] 2026-11-08: with cod3_native_forget_level, the first native frame after a level loads forgets the
// level before, so a long session holds one level's textures and meshes, not every level's (f232: after mp_merv and
// mp_fuel both stayed). One slow frame, as at any level's start. On LiveFrame's thread, like every cache here.
// [acct2-bro] 2026-11-28 pools1128 v3: told two ways, each on every instance: the load count (diag::LevelLoadEnd, from
// this console's own SV_SpawnServer hook) and the world's name this renderer reads (WorldName), taken once it reads
// the same two frames running (Cvar_Set frees the old text while this thread may read it). The first name read is
// no change (nothing before it, or this same world). A new name forgets at once, also where the hook never runs; the
// load that goes with it (the same world's, when the hook runs here) then forgets nothing more, so one level change
// is one forget either way. Neither depends on the frame rate: two reads of the same text, and a count.
void ForgetIfNewLevel(uint8_t* base) {
#if defined(COD3_NGL_VK)
  if (!REXCVAR_GET(cod3_native_forget_level)) return;
  static std::string world_seen, world_last;
  static bool world_known = false, load_owed = false;
  const std::string world = WorldName(base);
  const bool stable = !world.empty() && world == world_last;
  world_last = world;
  bool world_new = false;
  if (stable && !world_known) {
    world_known = true;
    world_seen = world;
  } else if (stable && world != world_seen) {
    world_new = true;
  }
  static uint32_t loads_seen = 0;
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  const bool load_new = loads != loads_seen && !REXCVAR_GET(cod3_debug_ngl_side_world_name_only);
  loads_seen = loads;
  if (!world_new && !load_new) return;
  // [acct2-bro] 2026-11-28 pools1128: keyed by the level's name and its load (the same level loaded again is a new
  // load too: its textures and meshes may land at the last load's places with other contents); one line a load
  static std::string level_seen;
  std::string level;
  {
    std::lock_guard<std::mutex> lock(g_level_name_mutex);
    level = g_level_name;
  }
  if (!world_new && load_owed && level == world_seen) {  // v3: the load of the world just forgotten for by its name
    load_owed = false;
    level_seen = level;
    return;
  }
  load_owed = world_new && !load_new;
  if (!world.empty()) {  // after a forget by the load alone too, so this world's name read next is no change
    world_seen = world;
    world_known = true;
  }
  const std::string shown = world_new ? world : level;
  const bool same = !world_new && !shown.empty() && shown == level_seen;
  level_seen = shown;
  uint32_t textures = 0, texture_room = 0, corners = 0, corner_room = 0;
  ngl_vk_room(&textures, &texture_room, &corners, &corner_room);
  REXLOG_INFO("cod3: ngl side: a new level ({}, load {}{}{}): every native texture and mesh of the level before is "
              "forgotten (ngl_vk held {} of {} textures, {} of {} corners)",
              shown.empty() ? std::string("unnamed") : shown, loads, same ? ", the same level again" : "",
              world_new ? (load_new ? ", its world name and load" : ", told by its world name") : "", textures,
              texture_room, corners, corner_room);
  ForgetEverything();
  HdPictures::Shared().LevelBegins();
#else
  (void)base;
#endif
}

#if defined(NGL_VK_PIPELINE_CACHE)
// [rexglue-native thread2] 2026-12-07 vkcache: ngl_vk's pipeline cache into its file after each level load,
// once the level has drawn for kPipelineCacheSaveDelay (the level's pipelines made: MSAA twins, camo). CoD3 never
// calls ngl_vk_shutdown (the SDK ends the device at exit), so these are its saves; ngl_vk writes nothing when no
// pipeline was made since the last one (a later level that needed none) and says a summary when it writes. Seconds,
// not frames: the same at any frame rate. On LiveFrame's thread, the one that uses ngl_vk.
constexpr std::chrono::seconds kPipelineCacheSaveDelay{5};
void SavePipelineCacheAfterLevelLoad() {
  static uint32_t loads_saved = 0, loads_waiting = 0;
  static std::chrono::steady_clock::time_point due;
  if (g_state != 1) return;
  const uint32_t loads = g_native_level_loads.load(std::memory_order_relaxed);
  if (loads == loads_saved) return;
  const auto now = std::chrono::steady_clock::now();
  if (loads != loads_waiting) {  // a new load seen: its delay starts now
    loads_waiting = loads;
    due = now + kPipelineCacheSaveDelay;
    return;
  }
  if (now < due) return;
  loads_saved = loads;
  if (ngl_vk_save_pipeline_cache() != 0)
    REXLOG_WARN("cod3: ngl side: ngl_vk's pipeline cache wasn't saved (stdout.txt says why)");
}
#endif

// side119: a live frame drawn natively, timed (a line every kDumpEvery frames drawn). side212: on the game's main
// thread, or on the worker with cod3_native_worker; one frame at a time either way, so its counters need no lock.
void LiveFrame(uint8_t* base, uint32_t root, uint64_t frame, Taken* taken = nullptr) {  // rn58a: taken
  g_frame_since_exit_fence.store(true, std::memory_order_relaxed);  // stuck0fix (AUDIT32 S1): OnLevelExit's forget
#if defined(COD3_NGL_VK)
  ++g_pool_frame;  // [acct2-bro] 2026-11-28 pools1128: for a refused texture's retry
#endif
  ForgetIfNewLevel(base);  // side230 ([acct2-bro] 2026-11-28 pools1128 v3: base, for the world's name)
  ForgetIfFull();  // side228
#if defined(NGL_VK_PIPELINE_CACHE)
  SavePipelineCacheAfterLevelLoad();  // [rexglue-native thread2] 2026-12-07 vkcache
#endif
#if defined(COD3_NGL_VK)
  {  // [rexglue-native] 2026-11-09: cod3_native_batched_textures as it is set now (it can change while the game runs);
     // only once ngl_vk has started (g_state 1: Dump starts it on the first frame; rn3 asked before that, was refused
     // for want of a device, and never asked again, so nothing was batched)
    static int asked = -1;
    const int want = REXCVAR_GET(cod3_native_batched_textures) ? 1 : 0;
    if (g_state == 1 && want != asked) {
      asked = want;
      const bool on = ngl_vk_set_batched_textures(want) == 0 && want;
      REXLOG_INFO("cod3: ngl side: new textures go to the graphics card {}", on ? "with the frame (batched)"
                  : want ? "one at a time (no room for the batch's staging buffer)" : "one at a time");
    }
  }
#if defined(NGL_VK_TEXTURE_FREE)
  {  // [acct2-bro] 2026-11-28 pools1128: cod3_native_texture_reuse as it is set now, once ngl_vk has started
    static int reuse_asked = -1;
    const int want = REXCVAR_GET(cod3_native_texture_reuse) ? 1 : 0;
    if (g_state == 1 && want != reuse_asked) {
      reuse_asked = want;
      ngl_vk_set_texture_reuse(want ? OnTextureReused : nullptr, nullptr);
      REXLOG_INFO("cod3: ngl side: a full native texture table {}", want ? "reuses the texture drawn longest ago"
                                                                         : "refuses new textures");
    }
  }
  {  // [acct2-bro] 2026-11-28 pools1128 (debug): cod3_debug_ngl_side_texture_pressure, after each start over
    static uint32_t pressure_forgets = ~0u;
    const int32_t pressure = std::min<int32_t>(REXCVAR_GET(cod3_debug_ngl_side_texture_pressure), 2000);
    if (g_state == 1 && pressure > 0 && pressure_forgets != g_forgets) {
      pressure_forgets = g_forgets;
      const uint32_t white = 0xFFFFFFFFu;
      int32_t made = 0;
      for (int32_t i = 0; i < pressure; ++i) made += ngl_vk_texture(&white, 1, 1) != 0;
      REXLOG_INFO("cod3: ngl side: texture pressure: {} of ngl_vk's texture numbers taken by textures nothing draws",
                  made);
    }
  }
#endif
#endif
#if defined(COD3_NGL_VK)
  if (g_state == 1) HdPictures::Shared().BeginFrame();
  const uint64_t solid_draws_before = g_parts.solid_draws;
#endif
  static uint64_t live_frames = 0, live_since = 0;
  static double live_total_ms = 0.0, live_max_ms = 0.0;
#if defined(COD3_NGL_VK)
  // [rexglue-native] 2026-11-09: what the frames made new, summed between lines, and the slow frames' lines
  static FrameMade made_since;
  static int slow_lines = 0;
  g_frame_made = FrameMade{};
#endif
  const auto start = std::chrono::steady_clock::now();
  static auto line_at = start;  // side124: the game's frame rate between lines (a list send a frame)
  Dump(base, root, frame, false, taken);  // rn58a
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  live_total_ms += ms;
  live_max_ms = std::max(live_max_ms, ms);
  ++live_since;
#if defined(COD3_NGL_VK)
  if (g_parts.solid_draws != solid_draws_before) HdPictures::Shared().WorldDrawn();
  made_since.textures += g_frame_made.textures;
  made_since.meshes += g_frame_made.meshes;
  made_since.texture_ms += g_frame_made.texture_ms;
  made_since.handed_ms += g_frame_made.handed_ms;
  if (ms > 50.0 && slow_lines < 60) {  // [rexglue-native] 2026-11-09: what a long native frame was spent on
    ++slow_lines;
    REXLOG_INFO("cod3: ngl side: live: frame {} took {:.1f} ms natively: {} new textures ({:.1f} ms, {:.1f} of it "
                "handing them to ngl_vk), {} new meshes{}",
                frame, ms, g_frame_made.textures, g_frame_made.texture_ms, g_frame_made.handed_ms,
                g_frame_made.meshes, slow_lines == 60 ? " (no more of these lines)" : "");
  }
#endif
  // a line every kDumpEvery frames drawn, and early ones (side122: a slow run never reached the first)
  if (++live_frames % kDumpEvery == 0 || live_frames == 30 || live_frames == 120) {
    const double seconds = std::chrono::duration<double>(start - line_at).count();
    line_at = start;
    REXLOG_INFO("cod3: ngl side: live: {} frames drawn natively so far; the last {} took {:.2f} ms on average, {:.2f} "
                "ms at most (frame {}); the game at {:.1f} frames a second", live_frames, live_since,
                live_total_ms / live_since, live_max_ms, frame, seconds > 0.0 ? live_since / seconds : 0.0);
    const double n = static_cast<double>(live_since);
    const double waited_ms = static_cast<double>(g_worker_wait_ns.exchange(0, std::memory_order_relaxed)) / 1e6;
    double gpu_wait_ms = 0.0;  // side219: of the drawing, the time ngl_vk waited for the GPU's last frame
    double staged_mb = 0.0;    // side220: corners and indices copied to the GPU, and full halves waited for
    uint64_t staging_flushes = 0;
#if defined(COD3_NGL_VK)
    gpu_wait_ms = static_cast<double>(ngl_vk_take_gpu_wait(nullptr)) / 1e6;
    staged_mb = static_cast<double>(ngl_vk_take_staging(&staging_flushes)) / (1024.0 * 1024.0);
#endif
    REXLOG_INFO("cod3: ngl side: live: a frame's parts in ms: the scene walk {:.2f}, sky {:.2f}, solids {:.2f}, "
                "effects {:.2f}, shadow and grass {:.2f}, quads {:.2f}, drawing {:.2f} (waiting for the GPU {:.2f}), "
                "hand-over {:.2f}; the game's thread waited {:.2f} for the worker; {:.2f} MB a frame staged for the GPU "
                "({} full halves)",
                g_parts.scene / n, g_parts.sky / n, g_parts.solids / n, g_parts.effects / n,
                g_parts.shadow_and_grass / n, g_parts.quads / n, g_parts.drawing / n, gpu_wait_ms / n,
                g_parts.hand_over / n, waited_ms / n, staged_mb / n, staging_flushes);
#if defined(COD3_NGL_VK)
    {  // the graphics card's own time, from its time stamps (no line on a card without them)
      ngl_vk_gpu_times gpu = {};
      ngl_vk_take_gpu_times(&gpu);
      if (gpu.frames) {
        double worked_ms = 0.0;
        char by_part[512] = "";
        size_t used = 0;
        for (int part = 0; part < NGL_VK_GPU_PARTS; ++part) {
          const double part_ms = static_cast<double>(gpu.part_ns[part]) / 1e6 / gpu.frames;
          worked_ms += part_ms;
          used += std::snprintf(by_part + used, sizeof by_part - used, " %s %.2f;",
                                ngl_vk_gpu_part_name(static_cast<ngl_vk_gpu_part>(part)), part_ms);
        }
        REXLOG_INFO("cod3: ngl side: live: the graphics card worked {:.2f} ms a frame ({} frames timed)", worked_ms,
                    gpu.frames);
        REXLOG_INFO("cod3: ngl side: live: the graphics card's ms a frame by part:{}", by_part);
      }
    }
#endif
    REXLOG_INFO("cod3: ngl side: live: {} of {} frames started at the list send; the worker waited {:.2f} ms a frame "
                "for the game's render job", g_parts.at_send, live_since, g_parts.job_wait / n);
#if defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 ngl_vk only (a build without it: the 11-21 Windows log)
    LogSolidLaps(n);  // [acct2-bro] 2026-11-13 rn73b (debug)
#endif
#if defined(COD3_NGL_VK)
    {  // side229 [acct2-bro] 2026-11-08: f231 (cod3mp, one process) saw the solids' time grow 11 % in 80 s on mp_merv
       // and stay up after a level change while the data staged started over: does the scene or a cache grow?
      uint32_t textures = 0, texture_room = 0, corners = 0, corner_room = 0;
      ngl_vk_room(&textures, &texture_room, &corners, &corner_room);
      REXLOG_INFO("cod3: ngl side: live: a frame on average: {:.0f} solids in the scene, {:.0f} solid draws, {:.0f} "
                  "draws in all; cached: {} textures ({} Direct3D), {} meshes ({} second layers, {} tree parts, {} "
                  "sky), {} effect textures; ngl_vk holds {} of {} textures, {} of {} corners",
                  g_parts.scene_solids / n, g_parts.solid_draws / n, g_parts.all_draws / n, g_textures.size(),
                  g_d3d_textures.size(), g_meshes.size(), g_second_meshes.size(), g_tree_meshes.size(),
                  g_sky_meshes.size(), g_effect_textures.size(), textures, texture_room, corners, corner_room);
    }
#if defined(NGL_VK_TEXTURE_FREE)
    {  // [acct2-bro] 2026-11-28 pools1128: the native pools, and what happened to them since the last line
      ngl_vk_texture_counts counts{};
      ngl_vk_texture_pool(&counts);
      const PoolTally& t = g_pool_tally;
      REXLOG_INFO("cod3: ngl side: live: pools: textures {} of {} (highest {}, {} waiting, {:.0f} MB), refused {} ({} "
                  "for want of room), given back {}, reused {} ({} waited for the GPU); since the last line: made "
                  "again {}, reused {}, grey draws {}, meshes left out {}, frames with the 2D cut to 8192 quads {}, "
                  "without their 2D {}, not drawn {}",
                  counts.made, counts.room, counts.highest, counts.waiting, counts.bytes / (1024.0 * 1024.0),
                  counts.refused, counts.refused_full, counts.freed, counts.reused, counts.reuse_waits, t.remade,
                  t.reused, t.grey_draws, t.meshes_left_out, t.frames_2d_clamped, t.frames_2d_dropped,
                  t.frames_not_drawn);
      g_pool_tally = PoolTally{};
    }
#endif
    {  // [rexglue-native] 2026-11-09: the new textures and meshes since the last line, and how the textures went in
      uint64_t texture_flushes = 0;
      const uint64_t batched = ngl_vk_take_texture_uploads(&texture_flushes);
      REXLOG_INFO("cod3: ngl side: live: made since the last line: {} textures ({:.1f} ms, {:.1f} of it handing them "
                  "to ngl_vk; {} batched, {} full batches waited for), {} meshes",
                  made_since.textures, made_since.texture_ms, made_since.handed_ms, batched, texture_flushes,
                  made_since.meshes);
      made_since = FrameMade{};
      if (!TexturePack::InUse().empty()) REXLOG_INFO("cod3: ngl side: live: {}", HdPictures::Shared().Report());
    }
#endif
    g_parts = FrameParts{};
    live_total_ms = live_max_ms = 0.0;
    live_since = 0;
#if defined(COD3_NGL_VK)
    if (g_feed.handed || g_feed.dropped) {  // side121: the window feed (cod3_native_vulkan)
      LogPictureQueue();  // [microstutter] 2026-12-21
      REXLOG_INFO("cod3: ngl side: live: in the window: {} handed over ({:.2f} ms each on the drawing thread), {} "
                  "left out",
                  g_feed.handed, g_feed.handed ? g_feed.show_ms / g_feed.handed : 0.0, g_feed.dropped);
      g_feed.handed = g_feed.dropped = 0;
      g_feed.show_ms = 0.0;
    }
#endif
  }
}

// side212: the worker (cod3_native_worker). The game's main thread posts a live frame and goes on; the worker draws it
// with LiveFrame. The main thread waits for it at the next list send, before anything else there, so at most one frame
// is in flight and the frame counters, g_list_sends and ngl_vk are only ever used by one thread at a time.
struct Worker {
  std::mutex mutex;
  std::condition_variable posted, finished;
  bool busy = false;      // a frame posted and not yet drawn
  bool stopping = false;  // the program is ending: no more frames
  uint8_t* base = nullptr;
  uint32_t root = 0;
  uint64_t frame = 0;
};
std::atomic<Worker*> g_worker{nullptr};

void WorkerMain(Worker* w) {
#if defined(__linux__)
  pthread_setname_np(pthread_self(), "ngl worker");  // as the thread profiler and cod3_profile name it
  // side212b: a thread started from the game's main thread takes its affinity, and the SDK pins each XThread to one
  // CPU (xthread.cpp: 1 << its index), so the worker shared the main thread's CPU (side212: 62-89 fps). It may run on
  // any CPU but the first six, which the game's six XThreads hold (on any CPU at all on a PC with eight or fewer).
  cpu_set_t cpus;
  CPU_ZERO(&cpus);
  const long count = std::min<long>(sysconf(_SC_NPROCESSORS_ONLN), CPU_SETSIZE);
  for (long i = count > 8 ? 6 : 0; i < count; ++i) CPU_SET(i, &cpus);
  if (pthread_setaffinity_np(pthread_self(), sizeof(cpus), &cpus) != 0)
    REXLOG_WARN("cod3: ngl side: the worker keeps the game's main thread's CPU (pthread_setaffinity_np failed)");
#elif defined(_WIN32)
  // [rexglue-native] 2026-11-09: the same on Windows. SetThreadDescription (Windows 10 1607 on) is looked up rather
  // than imported, so the program still starts where it is missing. The CPUs as above, among the first 64 (one
  // processor group, as the SDK's own masks).
  using SetDescription = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  if (HMODULE kernel = GetModuleHandleW(L"kernel32.dll")) {
    const auto set = reinterpret_cast<SetDescription>(
        reinterpret_cast<void (*)()>(GetProcAddress(kernel, "SetThreadDescription")));
    if (set) set(GetCurrentThread(), L"ngl worker");
  }
  SYSTEM_INFO system{};
  GetSystemInfo(&system);
  const DWORD count = std::min<DWORD>(system.dwNumberOfProcessors, 64);
  DWORD_PTR cpus = 0;
  for (DWORD i = count > 8 ? 6 : 0; i < count; ++i) cpus |= DWORD_PTR{1} << i;
  if (!cpus || !SetThreadAffinityMask(GetCurrentThread(), cpus))
    REXLOG_WARN("cod3: ngl side: the worker keeps the CPUs Windows gave it (SetThreadAffinityMask failed)");
#endif
  std::unique_lock<std::mutex> lock(w->mutex);
  for (;;) {
    w->posted.wait(lock, [w] { return w->busy; });
    if (!w->stopping) {
      uint8_t* const base = w->base;
      const uint32_t root = w->root;
      const uint64_t frame = w->frame;
      lock.unlock();
      LiveFrame(base, root, frame);
      lock.lock();
    }
    w->busy = false;
    w->finished.notify_all();
  }
}

// Waits until the worker has no frame (the main thread's side; at once when there is no worker)
void WaitForWorker() {
  Worker* const w = g_worker.load(std::memory_order_acquire);
  if (!w) return;
#if defined(COD3_NGL_VK)
  g_at_send.Open(false);  // [thread2] 2026-12-15: never wait for a worker that waits for this thread (open: nothing)
#endif
  std::unique_lock<std::mutex> lock(w->mutex);
  if (!w->busy) return;
  const auto start = std::chrono::steady_clock::now();
  w->finished.wait(lock, [w] { return !w->busy; });
  g_worker_wait_ns.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                       std::chrono::steady_clock::now() - start)
                                                       .count()),
                             std::memory_order_relaxed);
}

// At exit (before ngl_side's own globals go): the frame being drawn finishes, and no other starts
void StopWorker() {
  Worker* const w = g_worker.load(std::memory_order_acquire);
  if (!w) return;
#if defined(COD3_NGL_VK)
  g_at_send.Open(false);  // [thread2] 2026-12-15: never wait for a worker that waits for this thread (open: nothing)
#endif
  std::unique_lock<std::mutex> lock(w->mutex);
  w->stopping = true;
  w->finished.wait(lock, [w] { return !w->busy; });
}

void PostToWorker(uint8_t* base, uint32_t root, uint64_t frame) {
  Worker* w = g_worker.load(std::memory_order_acquire);
  if (!w) {  // made once on the main thread, never freed: the thread waits for frames until the program ends
    w = new Worker();
    std::thread(WorkerMain, w).detach();
    std::atexit(StopWorker);
    g_worker.store(w, std::memory_order_release);
    REXLOG_INFO("cod3: ngl side: the native frames are read and drawn on their own thread (cod3_native_worker)");
  }
  std::lock_guard<std::mutex> lock(w->mutex);
  if (w->stopping) return;
  w->base = base;
  w->root = root;
  w->frame = frame;
  w->busy = true;
  w->posted.notify_one();
}

}  // namespace
}  // namespace cod3::ngl_side
