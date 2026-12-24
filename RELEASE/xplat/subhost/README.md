# xplat/subhost: the sub-process system

[acct2-bro] 2026-11-29. Owner 04:05: "a sub-process system so we don't have to re-load the windows on level change";
04:07: "every title should adhere to this sub-process system". The design, the measurements and each title's adapter
are in the claude.ai project's `claude/acct2-bro/SUBPROCESS-2026-11-29.md`.

A game that restarts its program (CoD3 at every mission and at the campaign/multiplayer switch, Big Red One and
Finest Hour at every level) closes its window and opens a new one each time. Started by the host instead, it keeps
one window for the whole session: the host owns the top-level window, and each program it starts puts its own window
inside it (X11: reparented; Windows: made a child window). Nothing is copied per frame and input goes to the game as
before. Off by default: a game started any other way behaves exactly as before.

| File | What |
|---|---|
| `subhost.c` | The host program (SDL3 for its window). |
| `../../ngl_vk/include/subhost_child.h` | The game's side, header only (on the include path with ngl_vk): one source |
| | file defines `SUBHOST_CHILD_IMPLEMENTATION` before `#include <subhost_child.h>`. |
| `CMakeLists.txt` | Builds `subhost` alone (`cmake -S xplat/subhost`, SDL3 found) or inside a title's build. |

Use:

```
subhost [--title T] [--width W] [--height H] [--fullscreen] [--background] [--log FILE] -- PROGRAM ARGS...
```

- The program finds `SUBHOST_WINDOW` and its channel (`SUBHOST_FD` on Linux, `SUBHOST_PIPE` on Windows) in its
  environment.
- When it ends after handing over its next command line (`subhost_child_spawn`), the host starts that one in the same
  window.
- Closing the host's window asks the game to close its own (it saves and ends as with its own close button); after
  10 s the host ends it.
- On Linux the host and the games use X11 (XWayland under Wayland): a Wayland window can't be put inside another
  program's.
- `--background` opens the window behind the one in use, without the focus (for tests).

The adapter a title needs (H1-H5) is in the design doc, section 4.
