# xplat/subhost: the sub-process system

Made on 2026-11-29, so that no game has to open its window again when the level changes. It is meant for every title.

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
