// cod3 - the game's films played by the PC (game/native_movies.h).
//
// [claude-9b-think] 2026-10-27 UNTESTED (owner 17:05, the host-decoder route; FINDINGS-NATIVE-MOVIES); v5/v6 by
// [acct2-ocr] 2026-11-14; played by [acct2-decomp]'s shared film player (SDK 0336, dev/agents/acct2-decomp/MOVIES.md).
// [native1201] 2026-12-01 UNTESTED (owner 2026-12-01 11:22 UTC: films decoded by FFmpeg, the translated decoder's
// use deleted): the PC's player is the only one. No setting and no fallback to the game's XMEDIA player: a film the
// PC can't open is handed to the game as ended (the game goes on as at a film's end, error logged once). Every way
// into the translated player is guarded (a critical line: see the guards at the end). With the native renderer the
// pictures go to the native side (ngl_side KeepFilmPicture, drawn under the game's own quads); otherwise the ImGui
// film layer draws them. cod3_debug_film_sync logs each picture's time against the sound's clock, and every film
// ends with one summary line (the A/V proof, W/native1201/E-input-net-movie/movies/PROOF-movies.md).
//
// How the game plays a film (default.xex; generated code): Game_PlayCinematic 0x824EED20(name) loads the sound
// track movies\<name>-<lang>.wma into memory and gives it to Treyarch's movie object (0x82126190: movie +1128 the
// bytes, +1132 the size; +1136 the volume), then Game_StartMovie 0x824D0258 opens movies\<name>.wmv and
// tlMovie_Open 0x82126B68 creates XMEDIA's player: 0x821CBA68(g_pd3dDevice, params, &movie->player (+340)) with
// params = {+0x00 4 (two read callbacks), +0x18 0, +0x1C 0 (the video and sound streams), +0x20 0x82126338
// (copies the sound bytes from memory), +0x24 0x82126AD0 (reads the .wmv through the movie's file reader),
// +0x28 movie, +0x2C movie (their contexts)}. From then on the game only calls the player through five
// wrappers: 0x821CB500 = slot +0x50 RenderNextFrame(flags, int* ms_to_next) (0x82126208 calls it until it isn't
// 0x166600E8, sleeps 50 ms when ms > 50, and sets the movie's "ended" (+344) on 0x16660026), 0x821CB510 = slot
// +0x60 Stop(flags), 0x821CB520 = slot +0x70 status (state, override, time; the game reads (override == 1 ?
// state : override), 2 = not ready), 0x821CB588 = slot +0x78 the sound's XAudio voice (0x821261A0 sets its
// volume when there is one), 0x821CB4F0 = slot +0x08 Release.
//
// Here the factory makes a stand-in instead (a few bytes of guest memory, never read by the game), and the five
// wrappers answer for it: the game's own loops, skip checks, loading-screen callback and Stop/Release run
// unchanged. Nothing of XMEDIA runs (no 0x8C arena use, no XAudio voice, no D3D thread ownership or Present from
// the player). [native1201] The game's own player is never made (the original factory is never called).
//
// What is seen: the PC's picture over the game's (FilmLayer, an ImGui background draw: behind every other
// ImGui window, so the skip prompt stays on top). The game's own frames during a film are a clear to black
// (0x8212AD78 / 0x8212B598) and at most two text lines (0x824D0038 -> 0x821355B8 -> 0x82134F70); those lines are
// captured and drawn again over the film. The sound plays through the SDK's host stream (0136) at the
// game's film volume (movie +1136: the music volume setting squared, Game_PlayCinematic), and the picture
// follows its clock.
#include "game/native_movies.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include <rex/audio/host_movie.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/immediate_drawer.h>

#include "game/guest.h"
#include "game/ngl_side.h"  // [native1201] TakesFilmPictures, KeepFilmPicture (thread2's E-movies handoff)

REXCVAR_DEFINE_BOOL(cod3_native_movies_probe, false, "cod3",
                    "At start: open movies/atvi.wmv and one level's film with the PC's film player, decode a "
                    "few seconds without showing them, and log what was found")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(cod3_debug_native_movies, false, "cod3",
                    "Log the films the PC plays, the game's calls to its player and the text lines captured")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [native1201] 2026-12-01 the A/V proof: one line per picture shown (its time in the film, the sound's clock then,
// the time since the film opened). The summary line at each film's end is logged either way.
REXCVAR_DEFINE_BOOL(cod3_debug_film_sync, false, "cod3",
                    "Log every film picture's time against the film's sound clock (the A/V check)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::movies {
namespace {

namespace g = cod3::guest;

constexpr uint32_t kOk = 0;
constexpr uint32_t kFail = 0x80004005;          // E_FAIL
constexpr uint32_t kEndOfFilm = 0x16660026;     // RenderNextFrame: the film is over
constexpr uint32_t kMovieSoundBytes = 1128;     // tl movie: the sound track in memory
constexpr uint32_t kMovieSoundSize = 1132;
constexpr uint32_t kMovieVolume = 1136;         // float
constexpr uint32_t kParamsType = 0x00;          // 4: two read callbacks
constexpr uint32_t kParamsContext = 0x28;       // the tl movie
constexpr uint32_t kMoviePlayer = 0x154;        // [native1201] tl movie: the player (the factory's out)
constexpr uint32_t kMovieFile = 0x48;           // [native1201] tl movie: -1 when no file is open (0x821269B8)

std::mutex g_mutex;
std::filesystem::path g_root;
std::string g_name;  // the film Game_PlayCinematic is starting (its argument)

// [native1201] the A/V record of one film: what was shown, against the sound's clock.
struct SyncRecord {
  std::mutex mutex;
  uint64_t pictures = 0;   // pictures shown
  double last_pts = 0.0;   // the last one's time in the film (s)
  double last_lag = 0.0;   // the sound's clock minus that time when it was taken (s; + = the picture late)
  double worst_lag = 0.0;  // the largest |lag| (s)
  uint64_t serial = 0;     // the last picture's serial (TakePicture)
};

struct Session {
  uint64_t id = 0;
  uint32_t proxy = 0;    // the stand-in player's guest address
  uint32_t movie = 0;    // the tl movie object
  std::string name;      // [native1201] Game_PlayCinematic's name (the log lines)
  bool started = false;
  bool first_call_seen = false;  // [acct2-ocr] v6: the game's first RenderNextFrame (a debug line)
  std::chrono::steady_clock::time_point opened = std::chrono::steady_clock::now();
  std::unique_ptr<rex::audio::HostMovie> film;  // [native1201] null: a film the PC couldn't open (ended at once)
  SyncRecord sync;
};
std::shared_ptr<Session> g_session;  // under g_mutex
std::atomic<uint64_t> g_session_ids{0};
std::atomic<bool> g_shutting_down{false};  // set by EndSession(.., true): no new PC film after it
uint32_t g_proxy_memory = 0;         // reused for every film

// The game's text lines over the film, captured from 0x82134F70 while 0x824D0038 draws them.
struct TextLine {
  std::string text;
  float x, y, sx, sy;
  uint32_t color;
};
std::vector<TextLine> g_lines;       // under g_mutex: this game frame's lines
std::vector<TextLine> g_lines_shown; // the last complete frame's
thread_local bool t_in_film_text = false;

std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return s;
}

std::filesystem::path FindFile(const std::filesystem::path& dir, const std::string& name) {
  std::error_code ec;
  if (std::filesystem::is_regular_file(dir / name, ec)) return dir / name;
  const std::string want = Lower(name);
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (Lower(it->path().filename().string()) == want) return it->path();
  return {};
}

// The picture file for a film: a 60 fps copy (VP9 .ivf, else a WMV2 .wmv) when cod3_smooth_movies is on and
// the setup tool made one, else the game's own.
std::filesystem::path VideoFor(const std::string& name) {
  std::filesystem::path root;
  {
    std::lock_guard lock(g_mutex);
    root = g_root;
  }
  if (root.empty() || name.empty()) return {};
  // cod3_smooth_movies (game/smooth_movies.cpp) by name: this file builds without it.
  if (rex::cvar::GetFlagByName("cod3_smooth_movies") != "false") {
    for (const char* ext : {".ivf", ".wmv"}) {
      auto p = FindFile(root / "movies60", name + ext);
      if (!p.empty()) return p;
    }
  }
  return FindFile(root / "movies", name + ".wmv");
}

std::shared_ptr<Session> Current() {
  std::lock_guard lock(g_mutex);
  return g_session;
}

// [native1201] One picture shown (from RenderNextFrame for the native side, or from the film layer): its time
// against the sound's clock, for the A/V record and the per-picture line.
void NoteShown(Session& s, const rex::audio::HostMovieFrame& picture) {
  const double clock = s.film ? s.film->Clock() : 0.0;
  const double lag = clock - picture.pts;
  uint64_t n;
  {
    std::lock_guard lock(s.sync.mutex);
    n = ++s.sync.pictures;
    s.sync.last_pts = picture.pts;
    s.sync.last_lag = lag;
    s.sync.worst_lag = std::max(s.sync.worst_lag, std::abs(lag));
    s.sync.serial = picture.serial;
  }
  if (REXCVAR_GET(cod3_debug_film_sync)) {
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - s.opened).count();
    REXLOG_INFO("cod3: film sync: {} picture {} pts {:.4f} s clock {:.4f} s lag {:+.1f} ms wall {:.4f} s", s.name,
                n, picture.pts, clock, lag * 1000.0, wall);
  }
}

// [native1201] A way into the translated XMEDIA player was taken (it never should be now): said once per place,
// counted always.
void Unreachable(const char* where) {
  static std::mutex mutex;
  static std::vector<std::string> told;
  static std::atomic<uint64_t> count{0};
  const uint64_t n = ++count;
  std::lock_guard lock(mutex);
  if (std::find(told.begin(), told.end(), where) != told.end()) return;
  told.emplace_back(where);
  REXLOG_CRITICAL("cod3: films: the game's own (translated) film player was reached: {} ({} so far); the PC's "
                  "player is the only one", where, n);
}

// [native1201] the session the ring hooks below ask about (game thread).
std::shared_ptr<Session> CurrentSession() { return Current(); }

}  // namespace

void EndSession(const char* why, bool shutting_down) {
  if (shutting_down) g_shutting_down = true;
  std::shared_ptr<Session> s;
  {
    std::lock_guard lock(g_mutex);
    s.swap(g_session);
    g_lines.clear();
    g_lines_shown.clear();
  }
  // Stop() joins the decode threads and closes the host sound stream (0138: stream_.reset()).
  if (!s) return;
  const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - s->opened).count();
  const double clock = s->film ? s->film->Clock() : 0.0;
  const double length = s->film ? s->film->duration() : 0.0;
  if (s->film) s->film->Stop();
  // [native1201] the A/V summary, one line per film (PROOF-movies.md reads it): pictures shown, the last one's time,
  // the sound's clock then and at the end, the worst lag.
  uint64_t pictures;
  double last_pts, last_lag, worst;
  {
    std::lock_guard lock(s->sync.mutex);
    pictures = s->sync.pictures;
    last_pts = s->sync.last_pts;
    last_lag = s->sync.last_lag;
    worst = s->sync.worst_lag;
  }
  REXLOG_INFO("cod3: films: {} ends ({}): {} pictures, the last at {:.3f} s (lag then {:+.1f} ms, worst {:.1f} ms), "
              "sound clock {:.3f} s, length {:.3f} s, {:.2f} s after it opened{}", s->name.empty() ? "?" : s->name,
              why, pictures, last_pts, last_lag * 1000.0, worst * 1000.0, clock, length, wall,
              s->film ? "" : " (the PC couldn't open it)");
}

namespace {

// A new PC film for the movie object the factory is making a player for. [native1201] Always a session: when the
// PC can't open the film, one without a film, which the game is told has ended (an error line says why).
std::shared_ptr<Session> OpenSession(uint8_t* base, uint32_t movie) {
  auto s = std::make_shared<Session>();
  s->id = ++g_session_ids;
  s->movie = movie;
  {
    std::lock_guard lock(g_mutex);
    s->name = g_name;
  }
  rex::audio::HostMovieOpen open;
  open.video = VideoFor(s->name);
  if (open.video.empty()) {
    REXLOG_ERROR("cod3: films: no picture file for '{}'; the film is skipped", s->name);
    return s;
  }
  const uint32_t bytes = g::ReadU32(base, movie + kMovieSoundBytes);
  const uint32_t size = g::ReadU32(base, movie + kMovieSoundSize);
  if (bytes && size && size < (64u << 20)) open.audio.assign(base + bytes, base + bytes + size);
  open.volume = g::ReadF32(base, movie + kMovieVolume);
  std::string error;
  s->film = rex::audio::HostMovie::Open(open, &error);
  if (!s->film) {
    REXLOG_ERROR("cod3: films: the PC can't play {} ({}); the film is skipped", open.video.string(), error);
    return s;
  }
  REXLOG_INFO("cod3: films: the PC plays {} ({}x{}, {:.2f} fps{})", open.video.filename().string(),
              s->film->width(), s->film->height(), s->film->frame_rate(), open.audio.empty() ? ", no sound" : "");
  return s;
}

bool IsProxy(uint32_t player) {
  auto s = Current();
  return s && s->proxy && s->proxy == player;
}

void Probe() {
  std::filesystem::path root;
  {
    std::lock_guard lock(g_mutex);
    root = g_root;
  }
  for (const char* name : {"atvi", "saint_lo"}) {
    rex::audio::HostMovieOpen open;
    open.video = FindFile(root / "movies", std::string(name) + ".wmv");
    auto sound = FindFile(root / "movies", std::string(name) + (std::strcmp(name, "atvi") ? "-en.wma" : ".wma"));
    if (!sound.empty()) {
      std::error_code ec;
      const auto size = std::filesystem::file_size(sound, ec);
      if (!ec) {
        open.audio.resize(size_t(size));
        if (std::FILE* f = std::fopen(sound.string().c_str(), "rb")) {
          open.audio.resize(std::fread(open.audio.data(), 1, open.audio.size(), f));
          std::fclose(f);
        }
      }
    }
    REXLOG_INFO("cod3: films: probe {}: {}", name,
                open.video.empty() ? std::string("no file") : rex::audio::HostMovie::Probe(open, 60, 2.0));
  }
}

}  // namespace

void SetFilmsRoot(const std::filesystem::path& root) {
  {
    std::lock_guard lock(g_mutex);
    g_root = root;
  }
  if (REXCVAR_GET(cod3_native_movies_probe)) std::thread(Probe).detach();
}

bool FilmActive() { return Current() != nullptr; }

// ---------------------------------------------------------------------------
// UI thread: the picture and the game's text lines over the game's frame.
// ---------------------------------------------------------------------------
FilmLayer::FilmLayer(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate)
    : ImGuiDialog(drawer), immediate_(immediate) {}
FilmLayer::~FilmLayer() = default;

void FilmLayer::OnDraw(ImGuiIO& io) {
  auto s = Current();
  // [native1201] With the native renderer the pictures go to the native side (RenderNextFrame's hook), drawn under
  // the game's own quads, so the game's text lines need no redrawing here.
  if (!s || !s->film || !immediate_ || cod3::ngl_side::TakesFilmPictures()) {
    texture_.reset();
    serial_ = 0;
    return;
  }
  if (s->id != session_) {
    session_ = s->id;
    texture_.reset();
    serial_ = 0;
  }
  rex::audio::HostMovieFrame picture;
  if (s->film->TakePicture(serial_, picture)) {
    // [first cut] a texture per picture (the immediate drawer frees the old one once the GPU is done with it);
    // an UpdateTexture in the SDK's immediate drawers is the next step if this shows.
    texture_ = immediate_->CreateTexture(picture.width, picture.height, rex::ui::ImmediateTextureFilter::kLinear,
                                         false, picture.rgba.data());
    serial_ = picture.serial;
    NoteShown(*s, picture);  // [native1201]
  }
  if (!texture_) return;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y;
  const float aspect = float(s->film->width()) / float(std::max(1u, s->film->height()));
  float w = W, h = W / aspect;
  if (h > H) {
    h = H;
    w = H * aspect;
  }
  const ImVec2 p0((W - w) * 0.5f, (H - h) * 0.5f), p1(p0.x + w, p0.y + h);
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 255));
  dl->AddImage(reinterpret_cast<ImTextureID>(texture_.get()), p0, p1);
  // The game's text lines: drawn in its 640x480 screen, which the film's 16:9 picture covers.
  std::vector<TextLine> lines;
  {
    std::lock_guard lock(g_mutex);
    lines = g_lines_shown;
  }
  for (const TextLine& line : lines) {
    const ImVec2 at(p0.x + line.x / 640.0f * w, p0.y + line.y / 480.0f * h);
    // Guest color is 0xAARRGGBB; ImGui wants ABGR.
    const uint32_t c = line.color;
    const ImU32 col = IM_COL32((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, (c >> 24) & 0xFF);
    const float size = std::max(10.0f, 24.0f * line.sy * h / 480.0f);  // sy: f5, the y scale [to tune]
    dl->AddText(nullptr, size, at, col, line.text.c_str());
  }
}

}  // namespace cod3::movies

// ---------------------------------------------------------------------------
// Game thread: the hooks.
// ---------------------------------------------------------------------------
using namespace cod3::movies;

// Game_PlayCinematic(name): the film about to start. [acct2-ocr] 2026-11-14 v5: not hooked here; ui/film_text.cpp
// hooks it (the films' cards in the chosen language) and passes the name on first (NoteFilmName), so the two
// can't both define the hook (v4's link error: multiple definition of sub_824EED20).
void cod3::movies::GuardReached(const char* what) { Unreachable(what); }

void cod3::movies::NoteFilmName(const std::string& name) {
  std::lock_guard lock(g_mutex);
  g_name = name;
}

// The player factory: (device, params, IXmvPlayer** out) -> HRESULT. [native1201] The original is never called:
// every film is the PC's (a film it can't open is a session without a film, ended at once).
REX_HOOK_RAW(sub_821CBA68) {
  const uint32_t params = ctx.r4.u32, out = ctx.r5.u32;
  if (cod3::guest::ReadU32(base, params + kParamsType) != 4) {
    // The game has one caller, tlMovie_Open 0x82126B68, always with the two read callbacks (type 4).
    Unreachable("the player factory with another source type");
    ctx.r3.u64 = kFail;
    return;
  }
  if (g_shutting_down) {  // no new film once the SDK's audio is going (Cod3App::OnShutdown)
    ctx.r3.u64 = kFail;
    return;
  }
  EndSession("a new film");
  const uint32_t movie = cod3::guest::ReadU32(base, params + kParamsContext);
  auto s = OpenSession(base, movie);
  if (!g_proxy_memory) g_proxy_memory = rex::system::kernel_state()->memory()->SystemHeapAlloc(16);
  if (!g_proxy_memory) {
    REXLOG_ERROR("cod3: films: no guest memory for the player's stand-in; '{}' is skipped", s->name);
    ctx.r3.u64 = kFail;
    return;
  }
  std::memset(base + g_proxy_memory, 0, 16);
  s->proxy = g_proxy_memory;
  // [acct2-ocr] 2026-11-14 v6: the clock starts here, with the player, as the game's own player's does (v5 started
  // it at the game's first RenderNextFrame, which films3 d1c found 0.01-0.02 s later, so this changes little; it
  // keeps the film in time if a caller is slow to ask for frames). The films' cards in another language
  // (ui/film_text.cpp) are timed from this point too. Decoding began in Open; the clock runs with the sound (0138;
  // v4 ends the film with its pictures, as the game's player does).
  if (s->film) s->film->Start();
  s->started = true;
  {
    std::lock_guard lock(g_mutex);
    g_session = s;
  }
  cod3::guest::WriteU32(base, out, g_proxy_memory);
  ctx.r3.u64 = kOk;
}

// slot +0x50 RenderNextFrame(player, flags, int* ms_to_next) -> HRESULT.
REX_HOOK_RAW(sub_821CB500) {
  auto s = Current();
  if (!s || !s->proxy || s->proxy != ctx.r3.u32) {
    Unreachable("RenderNextFrame (0x821CB500) on a player that isn't the PC's");
    if (ctx.r5.u32) cod3::guest::WriteU32(base, ctx.r5.u32, 0);
    ctx.r3.u64 = kEndOfFilm;
    return;
  }
  if (!s->film) {  // [native1201] the PC couldn't open it: the game sees the film's end
    if (ctx.r5.u32) cod3::guest::WriteU32(base, ctx.r5.u32, 0);
    ctx.r3.u64 = kEndOfFilm;
    return;
  }
  if (!s->first_call_seen) {
    s->first_call_seen = true;
    if (REXCVAR_GET(cod3_debug_native_movies)) {
      const double since = std::chrono::duration<double>(std::chrono::steady_clock::now() - s->opened).count();
      REXLOG_INFO("cod3: films: the game's first frame call, {:.2f} s after the film opened (its clock {:.2f} s)",
                  since, s->film->Clock());
    }
  }
  s->film->SetVolume(cod3::guest::ReadF32(base, s->movie + kMovieVolume));
  // [native1201] With the native renderer: the newest picture due goes to the native side (this is called about 490
  // times a second while a film plays, whatever the frame limit: acct2-decomp fm2go2).
  if (cod3::ngl_side::TakesFilmPictures()) {
    rex::audio::HostMovieFrame picture;
    uint64_t have;
    {
      std::lock_guard lock(s->sync.mutex);
      have = s->sync.serial;
    }
    if (s->film->TakePicture(have, picture)) {
      cod3::ngl_side::KeepFilmPicture(picture.rgba.data(), picture.width, picture.height);
      NoteShown(*s, picture);
    }
  }
  const auto state = s->film->state();
  if (state == rex::audio::HostMovie::State::kEnded || state == rex::audio::HostMovie::State::kFailed) {
    if (ctx.r5.u32) cod3::guest::WriteU32(base, ctx.r5.u32, 0);
    ctx.r3.u64 = kEndOfFilm;
    return;
  }
  // Never more than 16 ms nor less than -50 ms (it calls again at once). [native1201] 2026-12-07 FPS-CHECK: the comment
  // said 50 ms, the value is 16 (the game's wait before its next call, not a frame time).
  const int ms = std::clamp(int(s->film->NextPictureIn() * 1000.0), -50, 16);
  if (ctx.r5.u32) cod3::guest::WriteU32(base, ctx.r5.u32, uint32_t(ms));
  ctx.r3.u64 = kOk;
}

// slot +0x60 Stop(player, flags).
REX_HOOK_RAW(sub_821CB510) {
  if (!IsProxy(ctx.r3.u32)) {
    Unreachable("Stop (0x821CB510) on a player that isn't the PC's");
    ctx.r3.u64 = kOk;
    return;
  }
  if (auto s = Current(); s && s->film) {
    // [acct2-ocr] v6: the film's clock as the game stops it (after Stop, the clock is only the sound decoded so far).
    if (REXCVAR_GET(cod3_debug_native_movies))
      REXLOG_INFO("cod3: films: the game stops the PC's film: {:.2f} s after it opened, its clock {:.2f} s",
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - s->opened).count(),
                  s->film->Clock());
    s->film->Stop();
  }
  ctx.r3.u64 = kOk;
}

// The status wrapper (slot +0x70): out[0] the state (2: not ready), out[1] the time played (ms).
REX_HOOK_RAW(sub_821CB520) {
  auto s = Current();
  const uint32_t out = ctx.r4.u32;
  if (!s || !s->proxy || s->proxy != ctx.r3.u32) {
    Unreachable("the status call (0x821CB520) on a player that isn't the PC's");
    cod3::guest::WriteU32(base, out, 1u);
    cod3::guest::WriteU32(base, out + 4, 0u);
    ctx.r3.u64 = kOk;
    return;
  }
  // [native1201] a film the PC couldn't open is ready (its first RenderNextFrame says it ended)
  const bool ready = !s->film || s->film->state() != rex::audio::HostMovie::State::kPrerolling;
  cod3::guest::WriteU32(base, out, ready ? 1u : 2u);
  cod3::guest::WriteU32(base, out + 4, s->film ? uint32_t(s->film->Clock() * 1000.0) : 0u);
  ctx.r3.u64 = kOk;
}

// slot +0x78: the sound's XAudio voice; none (the game then sets no voice volume; the volume is read above).
REX_HOOK_RAW(sub_821CB588) {
  if (!IsProxy(ctx.r3.u32)) Unreachable("the voice call (0x821CB588) on a player that isn't the PC's");
  if (ctx.r4.u32) cod3::guest::WriteU32(base, ctx.r4.u32, 0);
  ctx.r3.u64 = kOk;
}

// slot +0x08 Release(player).
REX_HOOK_RAW(sub_821CB4F0) {
  if (!IsProxy(ctx.r3.u32)) {
    Unreachable("Release (0x821CB4F0) on a player that isn't the PC's");
    ctx.r3.u64 = 0;
    return;
  }
  EndSession("released");
  ctx.r3.u64 = 0;
}

// [native1201] 2026-12-01 The movie layer's .wmv prefetch (A-fileio's "reader B": the same instance, the tl movie
// object's ring, vtable 0x82017B70) is not issued for the PC's films. Read in the decomp (82120000.c, 824E0000.c) and
// calls.tsv:
//  - the ring (4 slots of movie+0x14 = 4 MB, buffers at movie+0x20..+0x2C) is filled by 0x821267B0 -> 0x821266A8
//    (ReadFile in 128 KB pieces) and polled by 0x821264A0; its only reader is 0x821268C0 (memcpy out of the ring),
//    called only by the read callback 0x82126AD0, which only XMEDIA's player calls (params +0x24). The PC's player
//    never calls it, so every byte the prefetch reads goes to nobody (16 MB a film);
//  - 0x821267B0 is called by tlMovie_Open 0x82126B68 (after the factory), by the update 0x821269B8 and by
//    0x821268C0; 0x821269B8 (vtable slot 3) is what Game_PlayCinematic 0x824EED20 and the blocking loop 0x824EF308
//    spin on before a film starts ("prerolled": 0 while the player says not ready (status 2) or the ring isn't full);
//  - the stop 0x82126628 only waits for a read in flight (+0x160), and the end 0x82126CD8 frees the ring as before.
// So for the PC's films: no read is issued (0x821267B0 answers 1, "nothing to do", with no read in flight), and the
// update answers as the game's does when nothing is left to prefetch: ready once the PC's player is past its preroll
// (the status hook's "2"). The film loops, skip and stop run unchanged; only the wait for 16 MB of unused reads goes.
namespace {
bool OursMovie(uint8_t* base, uint32_t movie) {
  auto s = cod3::movies::CurrentSession();
  return s && s->proxy && cod3::guest::ReadU32(base, movie + kMoviePlayer) == s->proxy;
}
}  // namespace

REX_EXTERN(__imp__sub_821267B0);
REX_HOOK_RAW(sub_821267B0) {  // the ring's next read (r3 the tl movie object) -> 1: carry on, 0: failed
  if (OursMovie(base, ctx.r3.u32)) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_821267B0(ctx, base);
}

REX_EXTERN(__imp__sub_821269B8);
REX_HOOK_RAW(sub_821269B8) {  // the movie object's update (vtable slot 3) -> 1: ready to play
  const uint32_t movie = ctx.r3.u32;
  if (!OursMovie(base, movie)) {
    __imp__sub_821269B8(ctx, base);
    return;
  }
  auto s = cod3::movies::CurrentSession();
  const bool no_file = int32_t(cod3::guest::ReadU32(base, movie + kMovieFile)) == -1;  // the game's first test
  const bool prerolling = s && s->film && s->film->state() == rex::audio::HostMovie::State::kPrerolling;
  ctx.r3.u64 = (no_file || !prerolling) ? 1 : 0;
}

// 0x824D0038: the film screens' text lines (drawn through 0x821355B8 -> 0x82134F70).
REX_EXTERN(__imp__sub_824D0038);
REX_HOOK_RAW(sub_824D0038) {
  t_in_film_text = true;
  __imp__sub_824D0038(ctx, base);
  t_in_film_text = false;
  // [native1201] 2026-12-07 FPS-CHECK F1: this game frame's text lines are complete: show them. Published here, once
  // a game frame, where they were collected; the film's frame call (0x821CB500, about 490 a second whatever the frame
  // limit) swapped them before, so the shown list was mostly an empty one and how often depended on the frame rate.
  std::lock_guard lock(g_mutex);
  g_lines_shown.swap(g_lines);
  g_lines.clear();
}

// 0x82134F70 nglListAddString(font r3, text r4, f1 x, f2 y, f3 depth, f4 x scale, f5 y scale, color r8): one text
// line. Not hooked here (v3): ultrawide.cpp's hook of it calls this first, with the game's arguments. The
// arguments as the generated code uses them: f3 is stored in the list node (+8 and +28) and not passed on (the
// depth); f4 goes to the layout 0x821347A8 as its f3, which advances x by each glyph's width times it (the x
// scale); f5 goes as its f4, which advances y by the line height times it (the y scale). v2 took f3/f4 as x/y.
void cod3::movies::CaptureFilmTextLine(uint8_t* base, uint32_t text, double x, double y, double depth,
                                       double x_scale, double y_scale, uint32_t color) {
  if (!t_in_film_text || !FilmActive()) return;
  TextLine line{cod3::guest::ReadString(base, text, 256), float(x), float(y), float(x_scale), float(y_scale),
                color};
  if (REXCVAR_GET(cod3_debug_native_movies))
    REXLOG_INFO("cod3: films: text '{}' at {:.1f},{:.1f} depth {:.3f}, scale x {:.3f} y {:.3f}, color {:08X}",
                line.text, line.x, line.y, depth, line.sx, line.sy, line.color);
  std::lock_guard lock(g_mutex);
  g_lines.push_back(std::move(line));
}

// ---------------------------------------------------------------------------
// [native1201] 2026-12-01 Guards: the translated XMEDIA player and its WMV decoder are unreachable now (the factory
// above never makes one). Each entry below logs a critical line if anything still reaches it, then runs the game's
// code as before, so a missed path shows in the log instead of breaking a film. Not guarded here (hooked elsewhere,
// counted there): the video renderer's draw 0x821CDC88, Decode 0x8220D488, the present 0x821DC7F0 and the audio
// submit 0x821CD3F0 (fx_timing.cpp's movie counters, thread2's), GetOutput 0x8220D4E8 (ngl_side.cpp side123, removed
// by thread2's E-movies handoff). The census tool (D 6.0.3) shows them all without a reachable caller.
// ---------------------------------------------------------------------------
#define COD3_FILM_GUARD(name, what)       \
  REX_EXTERN(__imp__##name);              \
  REX_HOOK_RAW(name) {                    \
    cod3::movies::GuardReached(what);     \
    __imp__##name(ctx, base);             \
  }
// [native1201] 2026-12-01 the only ways in from outside the player are the factory and the five wrappers above
// (calls.tsv: no other direct call from game code into 0x821CB4F0-0x822BF4D8; no atexit registration from it). The
// guards below sit on the player's own first steps (names: dev/x360-family/libs/codec_names.tsv), its thread start
// and thread procedures, and the decoders' entries, so anything that ever reaches it is said once.
COD3_FILM_GUARD(sub_821CB598, "the XMEDIA player's channel setup (0x821CB598)")
COD3_FILM_GUARD(sub_821CC510, "the XMEDIA player's Direct3D resources (0x821CC510)")
COD3_FILM_GUARD(sub_821CD130, "the XMEDIA player's XAudio voice (0x821CD130)")
COD3_FILM_GUARD(sub_821CF578, "the XMEDIA player's WMA channel open (0x821CF578)")
COD3_FILM_GUARD(sub_821D6F00, "the WMA decoder's init (0x821D6F00)")
COD3_FILM_GUARD(sub_821DAE48, "the XMEDIA player's thread start (0x821DAE48)")
COD3_FILM_GUARD(sub_821DA860, "an XMEDIA player thread (0x821DA860)")
COD3_FILM_GUARD(sub_821DAB40, "an XMEDIA player thread (0x821DAB40)")
COD3_FILM_GUARD(sub_821DC298, "an XMEDIA player thread (0x821DC298)")
COD3_FILM_GUARD(sub_821DF2B8, "the XMEDIA stream decoder setup (0x821DF2B8)")
COD3_FILM_GUARD(sub_82219BD0, "the WMV decoder's init (0x82219BD0)")
COD3_FILM_GUARD(sub_8221E180, "the WMV decoder's per-picture decode (0x8221E180)")
#undef COD3_FILM_GUARD
