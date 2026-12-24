// f2 - "Take a screenshot" for the ports' F2 window (CONSOLE > Logs). [menus-native]
//
// [menus-native] 2026-11-25 (owner: "Please start porting over non-game specific settings from F2 to the other
// games") Call of Duty 3's F2 > Logs and reports > Take a screenshot (recomp/src/game/screenshot.h), for World at
// War, Call of Duty 2, Call of Duty 4 and Black Ops. Only the game's own picture is saved: the frame the GPU emulation
// last sent to the screen (the SDK's Presenter::CaptureGuestOutput), never the desktop or the port's own windows over
// the game (F2, the console). The files go where Call of Duty 3's go, named as its are:
//   userdata/logs/screenshots/shot-<YYYYMMDD>-<HHMMSS>.png   (-2, -3, ... when that name is taken)
// and they are never removed by the game. The ports' own debug screenshots (auto-NNNN.ppm, for tests) are separate.
// Capturing and writing run on a thread of their own, so the game and the F2 window never wait.

#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace rex::ui {
struct RawImage;
}

namespace f2::shot {

// Reads the game's latest picture; false when there is none yet.
using CaptureFn = std::function<bool(rex::ui::RawImage&)>;

// Once the GPU emulation is up: the folder (userdata/logs/screenshots) and how to read the picture. Starts the
// thread and gives the F2 window its button (f2::SetScreenshotHandler).
void Start(const std::filesystem::path& folder, CaptureFn capture);

// At shutdown, before the presenter goes: waits for a capture under way; no more are taken.
void Stop();

// Any thread: queues one. Returns the file name it will have, or empty when none was queued (not started, or one
// asked for less than half a second ago).
std::string Request();

}  // namespace f2::shot
