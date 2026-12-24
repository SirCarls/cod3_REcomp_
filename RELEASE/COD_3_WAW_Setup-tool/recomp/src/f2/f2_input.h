// f2 - [acct2-bro] 2026-11-29 Dear ImGui's keyboard shortcuts and the clipboard in every game's F2 window.
//
// Owner 2026-11-29 01:13: the crosshair code import "doesn't allow for copy and paste from clipboard". Two causes,
// both in how the SDK hands input to Dear ImGui 1.92.5 (thirdparty/imgui):
//   - Ctrl, Shift, Alt and Super never count as held. The SDK sends the keys themselves (ImGuiKey_LeftCtrl, ...) and
//     writes io.KeyCtrl, but since 1.87 NewFrame (UpdateKeyboardInputs) sets io.KeyCtrl from the ImGuiMod_Ctrl key's
//     own state (GetMergedModsFromKeys), which only io.AddKeyEvent(ImGuiMod_Ctrl, ...) changes. So Ctrl+V, Ctrl+C,
//     Ctrl+A and Ctrl+Z never reach a text box, on Windows as on Linux.
//   - On Linux nothing gives Dear ImGui the system clipboard: the platform's Platform_GetClipboardTextFn and
//     Platform_SetClipboardTextFn are unset, so it keeps its own copy (text copied in another program never arrives,
//     "Copy my code" never leaves). On Windows Dear ImGui's own Win32 functions are set and work.
// KeepImGuiInput (once a frame, from the overlay's draw, on the thread that runs Dear ImGui): each modifier's state
// given to Dear ImGui as the event it reads (from the left and right keys' states; AddKeyEvent drops an event that
// changes nothing, so a frame without a change queues nothing), and, where SDL's video is running (the SDK's Linux
// window), the clipboard through SDL3. Takes effect from the next frame's NewFrame (the event queue).

#pragma once

#include <string>

#include <imgui.h>

#if __has_include(<SDL3/SDL_clipboard.h>)
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>
#define F2_INPUT_SDL_CLIPBOARD 1
#endif

namespace f2 {

#if defined(F2_INPUT_SDL_CLIPBOARD)
inline const char* SdlClipboardText(ImGuiContext*) {
  static std::string kept;  // Dear ImGui reads the text right away (one caller at a time: its own thread)
  char* text = SDL_GetClipboardText();
  kept = text ? text : "";
  SDL_free(text);
  return kept.c_str();
}
inline void SdlSetClipboardText(ImGuiContext*, const char* text) { SDL_SetClipboardText(text ? text : ""); }
#endif

inline void KeepImGuiInput(ImGuiIO& io) {
  io.AddKeyEvent(ImGuiMod_Ctrl, ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl));
  io.AddKeyEvent(ImGuiMod_Shift, ImGui::IsKeyDown(ImGuiKey_LeftShift) || ImGui::IsKeyDown(ImGuiKey_RightShift));
  io.AddKeyEvent(ImGuiMod_Alt, ImGui::IsKeyDown(ImGuiKey_LeftAlt) || ImGui::IsKeyDown(ImGuiKey_RightAlt));
  io.AddKeyEvent(ImGuiMod_Super, ImGui::IsKeyDown(ImGuiKey_LeftSuper) || ImGui::IsKeyDown(ImGuiKey_RightSuper));
#if defined(F2_INPUT_SDL_CLIPBOARD)
  ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
  if (platform.Platform_GetClipboardTextFn != &SdlClipboardText && SDL_WasInit(SDL_INIT_VIDEO)) {
    platform.Platform_GetClipboardTextFn = &SdlClipboardText;
    platform.Platform_SetClipboardTextFn = &SdlSetClipboardText;
  }
#endif
}

}  // namespace f2
