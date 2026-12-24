"""The build pipeline.

    CoD3 ISO -> extracted game files -> ripped CoD3 data (Rust ripper)
    World at War (Steam folder / Xbox 360 image / PC disc) -> ripped WaW data
      (+ map packs from the official PC patches, for the discs)
    optional: ReXGlue SDK -> recompiled CoD3 (playable now) -> AppImage / .exe
    -> output folder -> cleanup

Every step can be re-run: finished work is detected and skipped, so a
canceled or failed build continues where it stopped.

Inputs are never modified or deleted: the CoD3 ISO / extracted folder and the
World at War source are opened read-only and are on the protected list that
every delete goes through (common.safe_rmtree). World at War is never run.
"""
from __future__ import annotations

import hashlib
import os
import re
import shutil
import struct
import sys
import threading
import time
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, List, Optional, Sequence

from . import (atlas_cells, binaries, cross, deps, map_packs, pc_check, rippers, sdk_shaders, upscale,  # [claude-9b-think]
               user_textures, waw)
from . import codegen_key, sdk_dates   # [waw-decomp] 2026-11-16 faster rebuilds (see those modules)
from . import common   # [acct2-ocr] 2026-11-22 the detailed log (common.free_text)
from . import build_failure, build_folder   # [acct2-bro] 2026-11-22 build folders as CMake judges them; whose error
from . import packaging   # [pkg-1215] 2026-12-15 every game's exe / AppImage / bin, with the disc's picture
from . import build_speed   # [waw-decomp/speed1] 2026-11-23 jobs, linker, compiler cache and link pool for this PC
from . import disc_programs, git_folder, sdk_builds, windows_shortcut   # [portable-1221] 2026-12-22
from . import pinned_sources   # [alt-downloads-1222] 2026-12-22 every place a source can come from
from .common import (APPROVAL, IS_LINUX, IS_WINDOWS, WORK_MARKER, Cancelled, Install, Log, Runner, SetupError,
                     build_path, claim_work_dir, dir_size, owns_work_dir,
                     exe_name, free_space, host_triple, human, is_within, overlaps, read_json, remove_build_link,
                     resolved, safe_rmtree, sha1_file, write_json)
from .xiso import XisoImage
from .build_result import BuildResult
from .project_paths import BuildCaches
from .game_kit import GameKit, LinuxKit, WindowsKit   # [portable-1221] 2026-12-22
from .sdk_builds import SdkBuild
from .start_check import START_CHECK   # [missing-deps] why a Linux game can't start

# Bump this with every release that changes the setup tool or what it builds (owner rule, 2026-10-14):
# the last number for fixes, the middle one for new features. repair.py compares it with the installed
# launcher's copy, so a bump also tells existing installs to refresh their launcher.
TOOL_VERSION = "2.62.0"  # 2.62.0: [alt-downloads] 2026-12-22 (owner: "need multiple github links and at least one or more non-github link", "make sure we are picking a specific version", "Allow for the user to supply the github zip downloads themselves within input") every download is in one list, data/dependencies.json, at one version with its SHA-256 or commit id and every place that has it; a place that fails or hands out another file is skipped and the next one used; the user's own downloads in the input folder are used first, GitHub's source zips included; Rust and its libraries are pinned files too, without rustup; the camo and glove rippers come from their makers' own pages, and a newer file than the tested one is only used after a question (c3w/ripper_downloads.py); docs/DOWNLOADS.md. 2.61.0: [portable-1221] 2026-12-22 a build and a game say in plain words when the disc is another edition than the one the port is made from (c3w/disc_programs.py, xplat/disc_program.h); a second disc of the same game replaces every file of the first in the game folder; Big Red One's multiplayer builds on a Windows that allows no links. 2.60.0: [portable-1221] (owner 2026-12-22 06:25 UTC "so we just give it the setup tool and the isos.") on a Windows PC with nothing installed, the setup tool now builds every game by itself: it uses llvm-mingw, the compiler that already made the Windows versions on Linux, so there is one Windows build on both systems and Visual Studio, winget and administrator rights are gone. Every tool it needs (Python included) is a download from its official page, checked against its SHA-256 and unpacked into work/tools; nothing is installed. "setup.bat ... --yes" asks nothing and waits for no key, BUILD RESULT.txt in the game's folder says how a build ended, Check this PC names Windows 11's Smart App Control when it would stop the games, and Launcher.bat finds Python by a relative path, so the folder can be moved. 2.59.0: [acct2-main] (owner 2026-11-28 09:01 "Please start checking ALL F2 menu's for layout inconsistencies across games. Consider Cod3 the \"MASTER\"", 10:45 "stop waiting on me") one F2 layout in every game (recomp/src/f2/f2_layout.h: VIDEO, SOUND, LANGUAGE, GAME, CROSSHAIR, CONTROLS, INTERFACE, CONSOLE; SYSTEM, PERFORMANCE, EMULATION, LOGS and DVARS pages folded in), Call of Duty 3's Mouse aim and controller order in the other games, help texts checked against the code that reads each setting; and the release sync of every chat's landed work since 2.55.2 (make_release keeps AGENTS.md, CLAUDE.md and built programs out, owner 2026-11-27 11:13). 2.58.5: [rexglue-native thread2] Call of Duty 3 native: the uniforms', gun metal's, K98's and water's shader settings are looked up by name in each pass's own constant table, so the materials' no-shadow variants (settings one register lower) read the right values (mp_merv's K98 took its highlight power as the sun color; St-Bert's alpha-tested metal took the normal depth as the reflection). 2.58.4: 2.58.4: [rexglue-native thread2] Call of Duty 3 native: the water takes its settings by the material's own names (color, highlight, opacity, ripple scales and speeds, bump, eta); mp_merv's stream and one of Saint-Lo's waters, drawn with their materials' no-shadow technique (constants one register lower), had come out dark red with still ripples. 2.58.3: 2.58.3: [menus-native] F2 test scripts get a "shot" step (same as F2 > CONSOLE > Logs > Take a screenshot), Black Ops gets the bo1_f2_test_script setting like the other games, and 2.58.2's screenshot row was checked in each game (CoD2, CoD4, CoD4 MP, Black Ops, World at War: F2 opened, screenshots written, no new errors; WaW from a full build of P) before going back into RELEASE. # 2.58.2: [menus-native] (owner 2026-11-25 "Please start porting over non-game specific settings from F2 to the other games"): World at War, Call of Duty 2, Call of Duty 4 and Black Ops get Call of Duty 3's "Take a screenshot" (F2 > CONSOLE > Logs, or LOGS on Black Ops). It saves the game's own picture to userdata/logs/screenshots/shot-<date>-<time>.png, as Call of Duty 3 does (recomp/src/f2/f2_screenshot.cpp, on a thread of its own). 2.58.1: [menus-native] the shared F2 CONSOLE page builds without the SDK logging when F2_NO_PROBLEM_LOG is defined (no Problems tab; for Big Red One, which has no SDK log sink). The other ports are unchanged. 2.58.0: [setup-layout] (the Big Red One port's game.language, 2026-11-25): Big Red One's Play page gets a Language row (French, Spanish or Italian; BRO_LANGUAGE), open only for a build from the European disc, the one disc with more than one language (the World discs are English only, the German one German only); a start from another disc leaves it out. "Save the textures the game uses" says that only the few textures made at start-up come that way now. 2.57.5: [rexglue-native thread2] Call of Duty 3 split screen, native: every player gets the sun's shadow (one shadow map per view, full resolution; before, only the view whose camera most draws shared had one, and which view hopped from frame to frame) and every player gets their own grass (each view's own list and camera; before, only the first view had grass). ngl_vk gains ngl_vk_set_sun_shadows (up to 4 maps, their extra memory made only when split screen first asks) and ngl_vk_add_grass (additive; single screen unchanged). 2.57.4: 2.57.4: [menus-native] Call of Duty 4 multiplayer builds recomp/src/ui/problem_log.cpp beside f2_console.cpp (its CONSOLE > Problems page needs it); a release test now checks that every shared source a port builds is in the tool and the release. 2.57.3: [menus-native] (owner 2026-11-25 "Please start porting over non-game specific settings from F2 to the other games"): World at War, Call of Duty 2 and Call of Duty 4 get Call of Duty 3's CONSOLE sub-tabs: Console, Problems (this session's warnings and errors from the game, the port and the SDK, grouped with counts and codes, filtered and copied for a bug report) and Logs (Log detail: the SDK's log_level, Normal or Debug); Black Ops gets Problems and Logs on a LOGS tab (it has no console hook yet). Shared in recomp/src/f2/f2_console.cpp; each port builds recomp/src/ui/problem_log.cpp. 2.57.2: [menus-native] (owner 2026-11-25 "Please start porting over non-game specific settings from F2 to the other games"): World at War, Call of Duty 2, Call of Duty 4 and Black Ops show the setup tool's version in the top left corner, as Call of Duty 3 does, read from the <game>.json the setup tool writes beside the game (or the build date when there is none); F2 > INTERFACE gets "Show the version number (top left)" (f2_show_version, on), shared in recomp/src/f2/f2_common.cpp. World at War's INTERFACE page is now the shared one. 2.57.1: [rexglue-native thread2] Call of Duty 3 native: no scene fog on the surfaces of each scene's blended list, as the game draws that list after its fog pass (cod3_native_fog_like_game, on by default); Saint-Lo's P-47s in the fly-over are dark as in the game instead of fading pale into the fog. 2.57.0: 2.57.0: [setup-layout] (owner 2026-11-24 09:15 "Then add this option to the other games"): Big Red One's HD textures cover every level: the ripper reads the disc's level archives (.cod, KAPF: 4,251 textures, against 17 loose ones before; all 373 a played level loaded are found, with the keys the port looks them up by), so playing with "Save the textures the game uses" first is no longer needed; the saved ones are added with `--dump` (the start-up font and spinner). The ripper's output layout is 10 (bro-hd-textures takes --dump), so an older ripper is rebuilt; Call of Duty 3's ripped files are kept. 2.56.0's copy of the disc's loose textures (bro/hd/dump/disc) is removed. 2.56.1: [rexglue-native thread2] Call of Duty 3 multiplayer split screen, native: the menus' blur (behind the side selection) blurs each player's own view, as the game does (its effect 10 is called once per view, with that view's rectangle), one frame after the game's own picture like native's smoke and fire; before, split screen had no blur at all. ngl_vk gains ngl_vk_set_blanket_rects (additive). 2.56.0: [setup-layout] (owner 2026-11-24 09:15 "Then add this option to the other games"): Big Red One's tab gets "Make HD textures (waifu2x)" (Set up), "HD textures" and "Save the textures the game uses" (Play): the game saves each texture it loads into <output>/bro/hd/dump (BRO_TEX_DUMP_DIR), and a build rips those plus the disc's loose textures (`rip bro-hd-textures`) and upscales them into the pack a start passes as BRO_HD_TEXTURES (c3w/disc_hd.py). 2.55.1: [rexglue-native thread2] (owner 2026-11-24 15:12 "Stop waiting for me": the tested changes landed) Call of Duty 3: native resolution in native mode (the window picture, Hor+, 4:3, MSAA; render percent greyed), SDK patches 0322 (window size, never-scaled repaint) and 0323 (press latch from the first read: press Build to apply), the Use hold option on one scale (cod3_use_hold_ms choices here), keyboard and mouse taps never lost (input-port I4), the binoculars and per-step timers at any frame rate, the motion blur, old film and corona fades by real time, cod3mp hosting in 60 updates a second by default (cod3mp_server_hz 60) with every player moved in 1/60 s steps (cod3mp_move_hz 60), ngl_vk set_target_size v3, WaW r8 and the Mace lamp depth probe. 2.55.0: [menus-native, input-port] (owner 2026-11-24 16:18 "Please add other games' senstivity scaling. Please do the top 10 shooters that differ in their equations", 16:19 "please also add the modern-day call of duty sensitivity scale as an option"): the F2 window's Sensitivity scale (recomp/src/f2/f2_accel.cpp, every game that has the shared F2 window: Call of Duty 3, World at War, Call of Duty 2, Call of Duty 4, Black Ops) gains modern Call of Duty, PUBG, Battlefield 6, Halo Infinite, Escape from Tarkov and Rust (choices 9 to 14; earlier choices keep their numbers), their math in inputkit/sens_scale.h, and the "Sensitivity there" slider reaches each game's own top; Black Ops links inputkit. Call of Duty 2 gets F2's CROSSHAIR page (recomp_cod2/src/cod2_f2.cpp: CS2-style crosshairs drawn in place of the game's own, with its spread, turret and vehicle crosshairs; campaign and multiplayer). 2.54.3: [menus-native] Black Ops gets the F2 settings window (recomp_bo1/src/bo1_f2.cpp and the shared recomp/src/f2/ sources): VIDEO, SOUND, GAME (player, language), CONTROLS, INTERFACE, PERFORMANCE and EMULATION. 2.54.2: [menus-native] World at War gets CoD3's "Skip the start-up film" (waw_skip_intro_movies, a Cbuf_AddText hook that drops Com_Init's "cinematic treyarch"), and WaW, CoD2 and CoD4 get the "Even turning at high frame rates" row (<game>_mouse_resample). 2.54.1: [menus-native] (owner 2026-11-24 15:55 "Start working all of what can be ported from our cod3 f2 menu to the other games"): the F2 window shared by World at War, Call of Duty 2 and Call of Duty 4 (recomp/src/f2/f2_common.cpp) gains Call of Duty 3's HDR rows (VIDEO > Picture: HDR output, white level, highlight level; SDK display_hdr) and its Console language row (GAME > Language; SDK user_language). 2.54.0: [setup-layout] (owner 2026-11-24 09:15 "Then add this option to the other games"): Finest Hour's tab gets "Make HD textures (waifu2x)" (Set up) and "HD textures" (Play): the build rips COD.PAK's textures (`rip fh-hd-textures`) and upscales them into <output>/fh/hd, a start passes FH_HD_TEXTURES (c3w/disc_hd.py, shared with Big Red One later). 2.53.0: [setup-layout] (owner 2026-11-24 13:53 "Please continue working"): the ripper gains `rip fh-hd-textures` (Finest Hour's textures from COD.PAK) and `rip bro-hd-textures` (Big Red One's DDS textures), output layout 9, so an older prebuilt ripper is rebuilt; CoD3 rips are kept. 2.52.0: [setup-layout] (owner 2026-11-24 13:53 "Please continue working"): World at War's HD texture pack is made from the disc's own fastfiles (`rip waw-hd-textures`, with the disc's highmip/ levels): no playing with "Save the textures the game uses" first, and every level is covered; the ripper's output layout is 8, so an older ripper is rebuilt (Call of Duty 3's ripped files are kept). 2.51.3: [menus-native] cod3mp Pause > OPTIONS: a page longer than the panel (CONTROLLER) shows which of its rows are on screen after its title, e.g. "CONTROLLER  1-10 / 14", and updates as it scrolls. 2.51.2: [menus-native] (owner 2026-11-24 12:37 "every game needs to be able to function propery regardless of FPS."; FPS-RULE14 I7): Call of Duty 3's mouse menus wait for both 120 frames and 2 seconds before giving up on a click, hover walk or slider drag, so a click is no longer dropped when uncapped or at very low fps; cod3mp's Pause > OPTIONS page tracks the game's frame counter as well as time, so below about 4 fps it no longer jumps back to its list every frame. 2.51.1: [menus-native] (owner 2026-11-24 "every game needs to be able to function propery regardless of FPS. This is a project wide rule."): Call of Duty 4's frame limit (the F2 window's slider, cod4_max_fps and the setup tool's Play options) goes from 0 to 1000 frames a second, as the other games', instead of stopping at 60 (F2) or 250. 2.51.0: [menus-native] (owner 2026-11-24 03:26 "for cod3 please move ALL the controller specific settings under the controller settings sub tab."): Call of Duty 3's Pause > OPTIONS keeps only the shared rows on its list (crosshair, friendly tags, volume, subtitles, field of view); invert aim, vibration, the two controller sensitivities and alternate tank control are on CONTROLLER with the stick rows, and the mouse and key rows (keys in prompts, key caps) move to AIM. In cod3mp, CONTROLLER holds every controller row (stick and button layouts, sensitivities, invert, toggle ADS, sticky aim, alternate tank control, vibration, button pictures and colors) and scrolls past the panel's ten rows. 2.50.1: [setup-layout] SDK patch 0321 (texture capture) reads a captured.tsv saved with CR LF line ends (edited on Windows): a key-only line no longer keeps its \r, so that texture isn't captured again (win-builds' platform_check finding; one SDK rebuild). 2.50.0: [setup-layout] (owner 2026-11-24 11:31 "it should be portable."; chose "Both"): Call of Duty 3 keeps its settings, saves and log in its own folder, always: a folder it can't write ends the game with a message saying to move it (and where an earlier version put such files), instead of moving them to ~/.local/share or %LOCALAPPDATA% (user_root.h); Build and Play check the output folder first and say the same. 2.49.3: [input-port] Big Red One and Finest Hour get the controller database (data/input/gamecontrollerdb.txt and its license) next to their programs, as the other games do, so pads SDL has no built-in mapping for (many Switch, GameCube and third-party ones) work there too (c3w/controller_db.py). 2.49.2: [input-port] (owner 2026-11-24: "make the controller module from our cod3 project work in the others", "Same goes with how the mouse works"): World at War, Call of Duty 4 and Call of Duty 2 are configured with -DINPUTKIT_DIR, the project's shared input library (inputkit/: key names, binds, dead zone, the mouse queue and the pointer capture), and their work folders get a copy of it; Call of Duty 3 uses it too, and split-screen players no longer take each other's mouse motion. 2.49.1: [setup-layout] (owner 2026-11-24 11:12 "the language options need to be more concise", 11:12:58 "Allow for two selections. One for voices and the other for text."): the Play page's Language tab has two rows, Voices and Text; saving Voices sets the console language (films, the Fr/Es/It disc), and the text-by-kind rows, the fonts' letters and Console language stay in F2. Audit fix: with a game folder the game can't write, the setup tool reads and saves the settings in the folder the game uses instead (user_root.h). 2.49.0: [setup-layout] HD textures for World at War, CoD2 and CoD4 (SDK patch 0321 texture capture, the ripper's captured-textures, the HD textures section on each game's Play page). 2.48.1: [rexglue-native] SDK patch 0320: the presenter's guest output image can be copied into (the native renderer on a device of its own no longer floods the validation layer; one SDK rebuild). 2.48.0: [acct2-bro] Windows setup: build folders made through an old or renamed work-folder path are started over (the configure no longer stops with no ngl_vk), ImGui's data is imported from the SDK's DLL on Windows (the link error on ImGuiTextBuffer::EmptyString), and a compile or link error in the code this tool builds now says it is the tool's to fix, not the PC's. 2.47.0: [acct2-bro] (owner 2026-11-21 23:19 "Please prepare a sync with release, I want to fix this windows compilation error."): a Windows build without the Vulkan SDK compiles again (ngl_side.cpp, 11-21 10:12), with everything landed since 2.46.0 (the setup tool review fixes and Finest Hour tab, the sharp crosshair, text buffers and language rows, the native renderer model detail work, the cod3mp map-switch crash fix, Big Red One sound when the output comes late). 2.46.1: [acct2-decomp] (owner 2026-11-21 09:58 "Start looking for logical problems and fix them within the setup tool. Think about windows and linux, their dependencies and various edge cases."): A rebuild from another disc (another region, or a censored copy) takes every game file from that disc again; files of the old disc that happened to have the same size were kept before, so the two discs mixed. The old disc's own files are removed when they are unchanged (size and MD5 from its file list). Taking the same disc out again still keeps the censored campaign's swapped files. A download whose connection closes early is now an error instead of a finished file, and a reply cut off mid-transfer is a plain error, not a traceback. Linux, setup.sh: picks a Python 3.9+ that has Tkinter (also the system's /usr/bin/python3 when a pyenv or conda python3 without it comes first), says so when the packages were installed but no such Python is found yet instead of stopping without a word, and a broken extra apt repository no longer stops the install. Windows (Git Bash, MSYS2, Cygwin), setup.sh: starts setup.bat through "call", so a folder whose name has ( ) & or other characters cmd treats specially works. Also (owner 2026-11-21 10:37 "Please check the logic on the censoring. Also alternate voices."): a new build into the same output folder keeps the censored campaign as it was (the files it had switched in are put aside in assets/censored/ before the disc's files are written again, then switched back; after a change to the other version's disc both versions stay ready to switch), and a change of disc keeps the earlier disc's voices, so Voices can still choose them. The censored box no longer counts a file twice (it showed "ready" with files missing). The built-in censor makes a picture again when its source (a new rip or upscale of the same size) or its region (a tool update) changed. Also (owner 2026-11-21 10:38 "Also f2 and setup tool for languages needs organization/grouping/tabbing"): the Play page's Game settings are tabs (Display, Graphics, Sound, Language, Controls, Cutscenes, Player); Language holds Voices (with Add voices from another disc under it), Text, Text by kind and Console language, each under its heading. In the game, F2 has a LANGUAGE tab next to SOUND with Text, Voices and Console language; SOUND keeps only the sound. Also (owner 2026-11-21 11:18 "Please review everything in setup tool. Also add finest hour to the tabs."): a Finest Hour tab (Set up, Play, Port status) builds Call of Duty: Finest Hour from your own Europe disc, on Linux for now (Windows later), the way Big Red One is built; its Play page starts it in a window or fullscreen, with vsync, a window size, a language and the films skipped or not, and the CLI has "fh check", "fh build" and "fh play". While compiling, the bar follows the build's count (it stood at 0%). Review fixes: Windows paths written \\?\C:\... are taken (WSL); an update key file that holds something unexpected is a plain error instead of a traceback; tasklist and ldconfig output in another code page no longer stops a check; a settings or state file that holds something other than an object (a list, null) reads as empty instead of failing later; a profile keeps Finest Hour's settings; the MD5 check's bar reaches the end when the folder has files of its own; a damaged disc image in the input folder can no longer ask for gigabytes of memory while the window opens. 2.46.0: [rexglue-native] (owner 2026-11-16 21:59 "Please check in with the other chats. Then sync with release."): The game window opens on its own display from the first frame, and a fullscreen window is fullscreen from the start (Linux and Windows); Big Red One takes a display setting for its window too. Controllers: GameCube and Switch pads and many others work through the controller database that now comes with the game (a gamecontrollerdb.txt of the player's own in userdata overrides it), with Nintendo buttons by position or by label. Sound comes back when the audio output appears late, goes away or changes. The game folder may be read-only: the user data then goes to the user's own data folder. On Windows, folders with non-ASCII characters and long paths work. The settings file is saved whole (a crash while saving can't empty it), and a settings file saved on Windows now loads on Linux (acct2-main's fix). Platform fixes: paths in logs as UTF-8, Unicode arguments when the game restarts itself on Windows, the setup tool on Python 3.9 and with LF line endings, a check for the C++23 library before a build, and libusb in the packages it installs. Big Red One's lift is kept per disc, so a rebuild is much faster (waw-decomp). Text set from a key follows a change of the text language in the in-game menus (acct2-main). CS2 crosshairs: share codes read and written as CS2 does, rows for weapons with their own reticle, mounted guns, tanks and jeeps and the grenade countdown, and the dynamic styles open with the game's own spread (acct2-ocr). F2's PERFORMANCE and EMULATION pages tidied. Debug tools for the native renderer's flicker (off by default). 2.45.0: [rexglue-native: acct2-bro] (owner 2026-11-15 18:25 "please sync with my folder."): Call of Duty 3's native Vulkan renderer further on (still off by default): the first-person hands with the game's own arm-skin numbers, the BAR's wood with its normal and specular maps, the Kar98k's shader with the game's own light, tint and shine. CS2's crosshair: T style keeps a dynamic crosshair still and hides its dynamic rows, and the rows shown follow the selection. With letterboxing off, the objectives page (Tab) no longer brings the cinematic bars back. The aim assist pulls as often at any frame rate, and a second guard against a crash while the trees load (acct2-main). The censor page's box and the campaign's sound bank in the memory shadow, off by default (acct2-decomp). Split screen: every player's crosshair follows that player's own settings and part of the screen, F2's Show crosshair with one player follows the controller played with, and the lamps' wall test and fade are kept for each player. 2.44.0: [rexglue-native: acct2-bro] (owner 2026-11-14 21:42 "Check in with the other chats and please sync my folders."; 23:04 "Please sync with release."): Call of Duty 3's native Vulkan renderer further on (still off by default): anti-aliasing (cod3_native_antialiasing), the smoke drawn whole, the island's river, soldiers and objects that flashed for one frame, the texture hitches, the gun and arms drawn about the camera, and an even picture pace (cod3_native_present_pacing, off by default). Big Red One: its films keep their timing above 60 frames a second (display.movie_lead_ms), the Xbox's gamma ramp in its window, the speed patch, F2 in bro.exe, and the setup tool builds it for Windows (acct2-ocr). CS2's crosshair in every F2 menu, one for each split-screen player, with the special crosshairs (acct2-ocr; the share codes acct2-decomp's). The Use hold, the F2 audit's fixes, map packs copied in by hand, the peer guard for position updates, the censor page (acct2-main). The campaign's memory report and move, off by default (acct2-decomp). World at War: a converted PC mod's zones, off by default (acct2-mods). ngl_vk: the window scaling passes (acct2-fh). 2.43.0: [rexglue-native: acct2-bro] (owner 2026-11-12 22:17 "Yes you can clean up, please keep going, sync to release."): Call of Duty 3's native Vulkan renderer further on (still off by default): it reads the game's moved memory and the trees' leaf cards; gun metal by the game's shader variants (the Springfield, the Thompson, the M1 Garand's lettering, the night level's Sten); anisotropic texture filtering as the game's picture has it; the lightmapped world's bump (step 1, off by default); Saint-Lo's far tree and folding table no longer drawn as a lantern's flame for single frames; the soldiers' simpler stand-in bodies drawn as the game's shader does. cod3_anim_lod_between_updates is on by default (both renderers): a frame that runs two game updates no longer swaps every soldier to the stand-in model for one frame. Call of Duty 4: cod4_native_vulkan, the native display mode (waw-decomp's round 6 of 2026-11-11, off by default). 2.42.0: [rexglue-native] (owner 2026-11-11 15:35 "Also get what you can to release and my on-HDD folder."): the chats' finished, tested work since 2.41.0 (rexglue-native, f2-menus, memory-360 and waw-decomp said yes on the board). Call of Duty 3's native Vulkan renderer further on (still off by default) with ngl_vk's heat haze; the game's memory past the Xbox 360's limits (memory-360: a report and test switches, all off); the F2 window's controller-buttons editor and text-language rows, Big Red One's pad binds; Call of Duty 2's and World at War's native windows and Call of Duty 4's native side and script folder (off by default). 2.41.0: [rexglue-native] (owner 2026-11-11 08:23 "Keep going, also perform a folder sync soon."; asked what goes in: "Whole folder"; 08:47 "keep going with the release sync"): every chat's finished work in the project folder since 2.40.0. Call of Duty 3's native Vulkan renderer further on (still off by default) and built into the Windows game too (COD3_NGL_VK_WINDOWS); the camera between game updates on carried and scripted rides; title update 3's campaign fixes redone on the disc code; battle actions at any frame rate; the F2 window in every game; text and voice languages; the setup tool's built-in insignia censor and its Textures & censoring page; Call of Duty 2, 4 and World at War's native sides and PC controls; Big Red One's F2 window; SDK patches 0180 (speaker layouts) and 0181 (Vulkan tessellation). 2.40.0: [rexglue-native] (owner 2026-11-10 12:33 "it's still not 1:1 so it shouldn't be the default. keep going, and sync release."): Call of Duty 3's native Vulkan renderer (cod3_native_vulkan, still off by default; nothing changes unless it or one of its checks is on) as it stands after three more days: the soldiers' uniforms, skin, eyes, helmets and plain heads, the guns' metal with its environment cube, the vehicles' treads and wheels and the goggle lenses drawn from the game's own shaders' numbers; the lanterns' glass and flame; the concussion effect (post effect 7); the trees' leaves by the game's leaf light; smoke and dust faded by the corners' depth, without the framed squares, and no longer cut off in busy scenes; each lit model's sun and its pass's values taken as the game drew it (no more models going lit, dark, lit from frame to frame); a hidden near scene (a ridden vehicle's treads) no longer drawn over the picture; other split-screen players' views; a live compare of the emulated and the native picture in the window (cod3_native_compare, Ctrl+Home, off); ngl_vk opens the Vulkan loader itself when it starts, so it can be built for Windows, but Windows builds stay without it for now (the first Windows try drew the forest wrong under Wine; COD3_NGL_VK_WINDOWS=ON to try it), so on Windows the setting is still ignored and said so in the log. ngl_vk also carries waw-decomp's and f2-menus' additions (exponential fog, a multiply blend, soft particles, an overlay hook), unused by Call of Duty 3. 2.39.0: [waw-decomp] (owner 2026-11-08 13:02 "Please include cod2 WAW and cod4 within this release"): World at War, Call of Duty 2 and Call of Duty 4 built from your own Xbox 360 disc the way Call of Duty 3 is, on the same ReXGlue SDK, patches and toolchain (c3w/x360_ports.py): each tab has Set up (the disc, checked against the programs the port was made for; Linux and Windows versions), Build, Play (campaign or multiplayer, fullscreen, mute, and the field of view, frame limit and film skipping where the port has them) and Port status; Call of Duty 4 gets a tab of its own; World at War keeps its content rip and Call of Duty 2 its New copy and LAN server; graphics through the SDK's GPU emulation for now; SDK patch 0315 (system link on UDP sockets without the VDP header, for Call of Duty 4); also `cod3_waw_setup.py cod2|waw|cod4 check|build|play`. 2.38.1: [acct2-bro] (owner 2026-11-08 12:43 "Please update release"): Big Red One: the films play with their pictures at every frame rate (a decode gate); CoD3-style key bindings and a settings file (config/bro.toml), and the look no longer turns on after a key is let go; aim zooms on foot; an on-screen frame rate counter (display.show_fps); an xboxrecomp patch that decodes lazily (a shorter recompile). The rounding fix for the soldiers that go wide or narrow is in but off (BRO_HOST_MXCSR=1 turns it on): on, it makes a still player creep at high frame rates, so it waits for a hand-written sine/cosine. 2.38.0: [acct2-bro] (owner 2026-11-08 07:27 "Please sync with release"): Call of Duty 3's native Vulkan renderer (cod3_native_vulkan, still off by default) toward 500 fps: the scene read on a thread of its own (cod3_native_worker), the picture drawn on the window's own Vulkan device (cod3_native_shared_device), corners kept on the GPU, the skinning folded, SDK patch 0314 for the host backend; post effect 3 (Island), the ground's second maps and other picture fixes; three opt-in tests (cod3_native_skip_game_draws, cod3_native_effects_whole_list, cod3_native_forget_level). Big Red One quits on SIGTERM and SIGINT with or without a window, and its build shows progress through the long recompile step. 2.37.0: [acct2-bro] (owner 2026-11-06 07:31): a Big Red One tab, built the way Call of Duty 3 is: your original Xbox disc (image or folder) on its Set up page, then Build (the disc checked and copied, xboxrecomp and Capstone fetched once after approval, default.xbe recompiled to C, bro/ built with CMake: Vulkan graphics, SDL2 sound), then Play with the port's own settings; Port status. Linux for now. Also `cod3_waw_setup.py bro check|build|play`. 2.36.0: [acct2-bro] (owner 2026-11-06): the native Vulkan renderer at NGL's level as a setting, off by default (cod3_native_vulkan in cod3/Display, campaign and multiplayer; Linux builds that find the Vulkan headers and glslc, elsewhere the setting is ignored and said so in the log): the GPU emulation off and every frame drawn by the project's own Vulkan library (ngl_vk/): the world, the soldiers, the gun, grass, sky, particles, the sun's shadow, depth of field and the campaign's tint, brightness and motion blur. With it off nothing changes. 2.35.1: [acct2-decomp] (owner 2026-11-06 02:06 "Ye this needs to be fixed ASAP"): Windows: a start that fails says why in a message box instead of ending without a word (SDK patch 0183: the window system, COM, an error while starting; the game: a log file it can't make or write, and what to do); the log file gets a name Windows can open when the game's folder path has characters outside the system's code page (multiplayer's log went to a wrong folder there, the campaign stopped). Linux unchanged. 2.35.0: [acct2-bro] (owner 2026-11-06): the native renderer at NGL's level, a first look, off by default (cod3_debug_ngl_side, campaign and multiplayer; drawn on Linux when the build finds the Vulkan headers and glslc, elsewhere it only counts): every few seconds the frame the game hands NGL (the world, the soldiers in their own looks and skins, the gun, grass, sky, particles, the sun's shadow) is drawn again by the project's own Vulkan library (ngl_vk/) and saved beside the game's screenshot of the same frame; cod3_debug_ngl_census logs what NGL draws a frame. Nothing changes unless one of them is on. 2.34.0: [acct2-main] (owner 2026-11-05): controller binds per player, split screen included, and up to three actions on one key or button (cod3_binds_pad_p1..p4); stick dead zone per player (cod3_deadzone_p1..p4); quick presses and 1000 Hz controllers (SDK 0073); multiplayer movement log: only local players count. 2.33.0: [acct2-ocr] (owner 2026-10-30 to 11-05): the game's text in 17 languages, switchable while playing (F2 > Sound > Text, next to Voices; cod3_text_language; campaign and multiplayer): menus, prompts, objectives, subtitles, loading tips, credits, the films' burned-in cards and the lines the game draws as they are (name tags with their ranks, intro cards) come from text packs (assets/text/<locale>.txt). The packs hold the game's own words, so they are made on the player's PC and are not part of the project; without them the game keeps its own text (a build copies the project's assets/text into the game folder when it is there). Russian, Chinese, Japanese and Korean are drawn through the game's own text path from the installed Noto fonts (SIL OFL 1.1); the marks the game's three fonts lack for the Latin languages („ “ « » ‘ ’ – ª º Ã Õ) are added to its fonts in memory from assets/text/fonts/<font>.fill.txt (cod3_font_fill; without them, plain stand-ins). Translated prompts keep the keyboard-and-mouse wording; color codes inside a line (names) are drawn in their colors; F2 > Controls > Controller has the stick dead zone (the game's joy_threshold). 2.32.1: [acct2-decomp] (owner 2026-11-05 09:36: a Windows build stopped at the SDK's install, "file INSTALL cannot find ...TracyClient.dll", the DLL gone right after it was linked; "remove the references to FSR 2 and 3"): the SDK is built without Tracy (only its Debug builds use it; one DLL fewer for an antivirus to take; owner 10:31 "Make this tracy setting a toggle within the setup tool": More options / --tracy, off by default), a file the build made going missing is explained (an antivirus, and what to do), AMD's FidelityFX SDK option (FSR 2 / 3) is gone, the fork remote check no longer prints "error: No such remote". 2.32.0: [acct2-decomp] (owner 2026-11-04): the campaign can be switched to the censored (German) textures and back on the Play page ("Censored campaign", campaign only: multiplayer has no censored files), or with `cod3_waw_setup.py censored`; it needs the other disc once (the German disc for an uncut game, an uncut disc for a German one), takes only the 84 texture-only level archives off it (the level text stays in your language) into assets/censored/, checked by MD5, and swaps them in place; links and paths outside the game folder are never followed. The discs' own files are listed with MD5 and size (c3w/disc_md5: USA/Europe, Fr/Es/It, Germany, Japan): `cod3_waw_setup.py verify-files` and Tools > Repair check a game folder or an image against them, and Repair takes a missing or cut-off file off the disc again. Xbox 360 map packs (STFS) can be added on the Add-ons page (multiplayer). Voices (the Voices setting in F2, both programs): a change of the soldiers' voice now follows in the middle of a level, bank by bank once nothing of it is playing (no sound is cut); a bank that keeps playing or needs more sound memory still changes at the next level load. Setup tool pass: Play, the censored box, Install missing and the user texture pack wait for a running job; Build is refused up front for an unknown disc or no version ticked; ~ and pasted quotes in paths work; jobs capped at the CPU count. F2 pass (both programs): the two Shader build threads sliders no longer move together; Mouse reset can't leave raw input and the stick emulation both on; rows that do nothing in the current mode are greyed (mouse rows without Keyboard & mouse, the skip prompt while auto-skip is on, scale for Xbox 360 original, debug screenshots unless Log detail is Debug); mouse yaw/pitch can't be set to 0; crosshair sliders match their settings' ranges; help texts fixed; duplicate names renamed. 2.31.1: [rexglue-native] multiplayer on Windows uses the graphics API chosen in F2 > Video (cod3_graphics_api), as the campaign does: cod3mp started Direct3D 12 whatever the setting said, so Vulkan and native rendering never ran in Windows multiplayer. 2.31.0: [rexglue-native] more native rendering, all opt-in (nothing changes unless its setting is set): SDK patches 0308/0309 (native resolves at a draw resolution scale: 1440p/4K on Vulkan, 4-player split screen at 2x: texture loads ~116 -> 0 MB a frame), 0311 (Vulkan async submit, with one submission a frame now working beside it: 4-player 11-15 % less work a draw), 0313 (right-sized native render targets: VRAM at 3x 3.6 -> 1.7 GB). 2.30.0: [claude-setup] (owner 2026-11-03 ~12:55-13:30): F2 > Game > Prompts > Button colors also offers Rainbow (^ colors), stepping through World at War's ^ colors like its rainbow names (the smooth one is Rainbow (smooth)); player names may carry World at War's color codes (^0-^9, ^: a rainbow, ^8 and ^9 the two team colors), shown in their colors under F2 > Player, split-screen names too (SDK patch 0165); every player name is made safe the same way by the game, the SDK and the setup tool (printable ASCII; no quotes, backslashes, % or ;; ^ only as a code; 15 or 14 bytes with the codes; a name with nothing visible falls back to the game's own). 2.29.0: [claude-setup] the project folder only (owner 2026-11-03 ~09:50-10:10): the prompts' button pictures look like the controller's own buttons by default; F2 > Game > Prompts > Button colors also offers Custom (the colors below it; picking a color switches to it), Rainbow and Gold (the old key-cap style) (cod3_glyph_color_mode replaces cod3_glyph_colors); the see-through key cap fill's swatch is solid on one half instead of a checkerboard, the default shown in the Default button's tooltip; in cod3mp split screen F2 > Crosshair has a Show crosshair box for each player; the setup tool's Controller button style offers each player's own controller (the game's default) and Nintendo. 2.28.0: [claude-5d] the setup tool can update itself, signed (owner 2026-11-03 08:19-08:20): it asks once whether it may check for new versions and fetches nothing before that (About > Updates to change); a new version is downloaded only when you approve, used only with the project's Ed25519 signature (every file's SHA-256 checked first), put in place at the next start, and can be undone; dormant until the owner makes the release keys (tools/sign_release.py, docs/UPDATES.md). 2.27.0: [claude-setup] the project folder only (owner 2026-11-03 "sync the folder with stuff that works"), claude-9b's tested items: system link between copies on one PC and the game's port 1000 moved to 31000 so system link works on Linux (SDK patches 0209 and 0210), the Create Match page no longer changes the map while the pointer rests on a row's name, cod3mp movement stages 1-2 (settings and logs only: nobody moves differently), the render lists' extra memory in cod3mp too, and the system link test helper (off). 2.26.0: [rexglue-native] native rendering, opt-in (nothing changes unless native_render_targets is set): SDK patches 0300 (a census of the EDRAM emulation's work, off), 0301 (native render targets: the Vulkan backend's render targets keep their own contents) and 0302 (native resolves: straight into guest memory and into their textures; 4-player split screen on 6 maps: texture loads 41 -> 0 MB a frame, the same frame rate and pictures). 2.25.0: [claude-9b] the Mace crash: the render lists' frame memory gets 8 MB of room past the end of each buffer (cod3_list_memory_extra_mb 8), and a broken scene node or a damaged effects pool is skipped instead of crashing (cod3_render_node_guard, cod3_fx_pool_guard, on; the owner played Mace at 60 fps and uncapped without a crash); holding the objectives key (Tab) keeps Mission Objectives open; even mouse turning at high frame rates is on by default (cod3_mouse_resample). Project folder only, for testing: AI soldiers see and hit the player above 60 fps again (cod3_move_keep_box, on: a usercmd with no movement step keeps the player's last box instead of a zero-size one; REA runs on Mace, uncapped: the AI's first sight check at him saw him 0% -> 41% of the time, hits on him 1 -> 10); the player's movement steps follow the game's updates (cod3_move_hz_sync, on); the CoD4 movement audit fixes; the multiplayer HD texture choice (cod3_mp_texture_policy); AI and effects diagnostics (off). 2.24.0: [claude-9b] starting another mission after one has run: the restart the game needs for it now starts clean and loads the mission that was asked for, instead of loading Saint-Lo and refusing it (the restart carries no launch data; console level commands go through the same guard: one level per process, no restart loop; checked: saint_lo -> blkbrn, saint_lo -> saint_lo, saint_lo -> devmap blkbrn, mace2 -> blkbrn, disconnect). Project folder only, not in RELEASE yet (it needs the folder's newer key-cap and cutscene code first): QTE key caps show again (they were drawn fully transparent on lines with only key names) and sit centered in the gap the hint leaves for them; the start-up hang when the logo movie is skipped in its first moments is gone (the skip waits until 250 ms into a movie, cod3_skip_movies_after_ms; 0 hangs in 80 starts). 2.23.0: [claude-9b] hitching: new shaders are built only on the pipeline threads, with no stand-in and no wait on the GPU emulation thread, and frames are shown while one is built (SDK patch 0145 and the game's defaults; frames over 100 ms after a level loads 10-17 -> 2-3 per scene, frozen pictures up to 2.9 s -> none, worst frame in play after the first 10 s 25-39 ms); the first slow frames after a level loads are held so the loading screen stays instead of a torn picture (SDK 0149, cod3_level_start_hold, on); HD textures can be spread over frames (SDK 0146, off) and shaders translated on a thread of their own (SDK 0148, off). 2.22.0:[claude-9b] riding a vehicle above 60 fps: the vehicle and the inside of the jeep stay still against the camera (cod3_server_smooth_body and cod3_server_smooth_ride, on; frame captures of the hostage ride: 0.6-1.0 px a frame, no 60 Hz pattern); a muzzle flash lights its surroundings for 30 ms at any frame rate instead of one drawn frame, which showed as a single white flash (cod3_muzzle_light_ms 30; 500 Hz captures in Saint-Lo: 2-4 ms -> 34-36 ms); the script threads keep destroyed fibers' stacks for the next ones and the C runtime counts its calls only when asked (together +2.5% fps in the campaign); SDK patch 0130: the GPU census switches read inline (0.7-0.9% of the GPU emulation thread). 2.21.0: [claude-9b] Sticky Aim (the campaign's aim assist) smooth above 60 fps: each pull turns the view over the next 50 ms instead of at once, at the same strength as at 60 fps (cod3_sticky_aim_smooth, now on), and no aim assist while the keyboard and mouse are in use (campaign); button prompts with the keyboard and mouse: stick wording in hints names the mouse and keys ("Use the mouse and [WASD] to move and look around."), quick mouse flicks no longer switch the prompts to controller buttons, a key cap leaves with its text (cod3_debug_key_caps for tests); SDK patch 0126: a draw that changes nothing reuses the last draw's Vulkan state (vulkan_reuse_draw_state, on; mp_merv 4 players +9 to +16% fps); the build packs the SDK's current GPU plugin after an SDK-only rebuild (the copy next to the program was left from the last link). 2.20.0: [claude-9b] aiming down the sights no longer judders above 60 fps: the gun's bob, aim fraction and lean are blended between the game's 60 updates a second like the camera (cod3_move_bob_smooth, cod3_move_aim_smooth, on; frame captures of the game window: the world moves evenly and the gun holds still within half a pixel; game/movement/hooks_sp.cpp, game/server_step.cpp, campaign); in, but off by default until they are right: cod3_sticky_aim_smooth (Sticky Aim's pull spread over every frame; still weaker above 60 fps), cod3_server_smooth_ride and cod3_server_smooth_ride_cams (the camera on a ridden vehicle placed on the vehicle as it is drawn; doesn't reach the picture yet); cod3_debug_ads_trace (the gun, camera and player each frame, game/viewmodel.cpp); the debug camera counter counts each frame under its own kind. 2.19.1: [claude-9b] the left-handed weapon (cod3_viewmodel_flip) draws solid: each material pass of the mirrored gun has its front face turned (the material's own culling goes to the GPU directly, not through the device; recomp/src/game/viewmodel_flip.cpp). 2.19.0: [claude-9b] 4-player split screen faster (SDK 0123/0124: about 9% less GPU emulation time a draw, mp_merv 4 players 42-44 -> 49 fps; 0125 an optional state-reuse log), the tank level faster (SDK 0072/0120/0121: 127 -> 153 fps), render scale up to 200% (cod3_render_percent 25-200, F2 slider, setup tool row), split-screen half views drawn in the picture's shape and each view's HUD squeezed around its own middle on wide pictures, the split-screen crosshair sized to its view, the console sets cod3mp_* settings, the MP host's game in fixed updates (cod3mp_server_hz, off), light coronas fade at the same speed at any fps, HUD and menu animations at real speed, the stairs camera above 60 fps, controllers' player order (SDK 0071), test helpers (cod3_test_autojoin, pads=N); the left-handed weapon (cod3_viewmodel_flip, off) is in but still draws wrong. 2.18.7: [claude-9b] movement no longer bounces at any frame rate (ClientThink_real's fix for a player held in place ran after usercmds without a movement step; movement/hooks_sp.cpp), the CoD4 movement style's camera is smoothed between its 8 ms steps, at 30 fps the campaign's game no longer runs at half speed (game/server_step.cpp), parts carried by vehicles are drawn with them between updates (cod3_server_smooth_stationary); F2 > Game > View: a vehicle FOV slider (cod3_vehicle_fov_scale, both programs); F2 > Game > Player and the Play page: names for split-screen players 2-4 (SDK patch 0122, user_name_2..4); faster GPU emulation in heavy scenes (SDK patches 0072: the statistics timers read the time-stamp counter; 0120: the per-draw timers only while the detailed log reads them; 0121: sampler settings and samplers cached, vulkan_sampler_cache); 2.18.6: [claude-9b] the campaign's game in fixed updates of 1/60 s again by default (cod3_server_hz 60; owner 2026-10-27: "start on the 60hz. This is priority one"): the soldiers, vehicles and other animated models no longer flicker above 60 fps (the renderer draws such a model once per game update, so a drawn frame without an update now makes them ready to draw again in the last update's pose: cod3_server_step_draw, on), and the crash after about 80 s at 60 Hz is gone (several updates in one drawn frame each sent the player a snapshot and overflowed the local packet queue; now only the frame's last update sends one); game/server_step.cpp, campaign; 2.18.5: [claude-9b] the fixed-rate game update (cod3_server_hz) off by default again (owner 2026-10-26: "People and various other entities are flickering": above 60 fps the frames without an update drew fewer things; game/server_step.cpp, campaign); F2: the Native renderer box greyed out (not ready), a sharpness slider for AMD CAS / FSR 1, the crosshair's "Show crosshair" box (the game's own option), "Reset colors" and a color of your own for each case the game colors (cod3_crosshair_own_colors), the sensitivity rows together (both programs); the game's Horizontal / Vertical sensitivity are the controller's only, the mouse has its own (Pause > Options > AIM: MOUSE SENSITIVITY; cod3_mouse_game_sensitivity brings back the old behavior); each split-screen player's custom crosshair in the middle of their own view (cod3mp; game/mp/hud_mp.cpp); multiplayer's special grenade key calls what the controller layout puts on the other shoulder (+class, the class item, in layout A; owner: "the lethal button switch had adverse effects"); Pause > OPTIONS' VIDEO / MOVEMENT / AIM row follows the mouse (left / right steps, hit areas to the midpoint); the key caps fade with their prompt; the player's name (SDK patch 0070 user_name: F2 > Game > Player, the Play page); the Play page takes a typed aspect ratio, render size and name; 2.18.4: [acct2-main] fixes 2.18.3's crash above 60 fps at the start of levels with vehicles (the wheels' pose was put back for a vehicle before its first physics step, when it has no wheel states yet); also SDK patch 0111 (the GPU thread's texture time in the slow-frame line). 2.18.3: [acct2-main] vehicles' wheels (and the tank treads on them) keep their pose between fixed physics steps above 60 fps, instead of jumping to the animation's pose in frames without a step (cod3_physics_vehicle_wheels, on by default; owner 2026-10-25: "vechicle's wheels seem bugged Tank treads included in this"). 2.18.2: [acct2-main] SDK patch 0110: HD replacement textures are read on a loader thread instead of the GPU emulation thread (texture_replacement_async, on by default), the game's own texture shown until the image is in: the stutters of up to ~360 ms (about 1 s at a level's start) when new HD textures came into view (owner 2026-10-25: "massively bad microstutters"). 2.18.1: [acct2-main] for the stutter hunt (owner 2026-10-25 04:12: "massively bad microstutters ... when assets need to be loaded"), both programs, cod3_log_detail verbose or debug only: the slow-frame line also says the texture data loaded, the shaders translated while a draw waited, the HD textures made and the GPU thread's busy time in that frame, and the worst of the slow frames it only counted; a new line every 10 s gives the spread of frame times (median, 99th, worst; frames over 1.5x and 2x the median, 50 ms, 100 ms) for the microstutters under the slow-frame bar. 2.18.0: [rust-renderer] the Rust renderer's first step past the skeleton, off by default (owner 2026-10-24: "we were working towards removing GPU emulation from rexglue"): cod3_renderer rust (both programs; default xenos) loads the GPU plugin's new host backend (SDK 0100), which keeps the game's GPU (registers, vblank, fences, swaps, the window and F2) but no GPU emulation, and hands every shader, draw, resolve and swap to the Rust library (engine/crates/cod3_render 0.2.0, ABI 2), which counts them in the log every 10 s; it draws nothing yet, so the picture stays black (dev/agents/rust-renderer/M0-ANSWERS.md section 3, step 2); the Windows programs link with --gc-sections when the Rust library is in (llvm-mingw), so the parts of Rust's standard library nothing calls stay out with their imports (its random keys wanted bcryptprimitives.dll's ProcessPrng, which Windows 7 doesn't have); 2.17.4: [rust-renderer] the Rust renderer's library (engine/crates/cod3_render, M0 skeleton: it draws nothing yet) is linked into cod3 and cod3mp when the build has Rust for its target (recomp/cmake/cod3_render.cmake, built offline with cargo; the setup tool passes COD3_ENGINE_DIR and COD3_CARGO), and the game's log says at start whether it is there and its ABI (owner 2026-10-24: "we were working towards removing GPU emulation from rexglue. Can you continue this work"; dev/agents/rust-renderer/M0-ANSWERS.md). 2.17.3: GPU diagnostics for the Rust renderer's first step, off by default (owner 2026-10-23: "how can we remove this need entirely while still using rexglue?"): gpu_census counts what the game's GPU commands use (packets, draws by primitive and render targets, resolve formats, shaders), gpu_skip_drawing runs the commands without drawing to measure the ceiling without the GPU emulation's drawing (SDK 0069); 2.17.2: a dead enemy's ragdoll keeps its pose between physics steps (owner 2026-10-23: "When killing an enemy in the campaign it will sometimes create a 'ghost' fading in-out still playing their scripted animations"): ragdolls already stepped at cod3_physics_hz with the other physics, but they set the body's bones only in a step while the animation sets them every frame, so above 60 fps the frames between steps showed the enemy's animation; such a frame now puts the ragdoll's pose back (cod3_physics_ragdoll_pose, on; the log names each ragdoll started and counts those frames; game/physics_step.cpp; campaign); 2.17.1: a voice language chosen in F2 reaches the soldiers at the next level load (owner 2026-10-23: "voice/language swapping isn't working from the f2 or setup tool until the whole game restarts"): banks the game keeps between loads (the battle chatter, the same level again) are released, registered again for the chosen voice and loaded again when SV_SpawnServer opens the level (game/voice_language.cpp; campaign); voices no longer play twice when the frame rate dips (owner 2026-10-23: "Voices will play twice, Often happening during in-game cutscenes. It happens when framerate dips I think"): the sound library's stuck-sound check waits 1000 ms instead of 32 before stopping a voice whose position stands still (cod3_sound_stall_ms, both programs; game/sound_stall.cpp); 2.17.0: the screen the game opens on (owner 2026-10-21: "we also need to add the feature to bind to a specific display"): F2 > Video > Display lists the screens by name and size, moves the window at once and keeps the choice by name, so a screen that isn't connected leaves the choice to the system (monitor_name with monitor; SDK patch 0068), and the automatic render resolution follows that screen; F2's VIDEO page in subtabs (Display, Resolution, Frame rate, Colors, Quality, Accuracy) and SOUND its own tab next to VIDEO (owner: "please make sub tabs for the video settings. Also sound needs to be right next to video within f2"); a freed object in the game's render lists is skipped and logged instead of being drawn (game/render_list_guard.cpp, cod3_render_list_guard; the checkpoint crash's signature; campaign); the game's on-screen check logged against the picture's width, cod3_cull_match_view widens it (game/view_cull.cpp, off by default; campaign); 2.16.1: the physics in fixed steps of 1/60 s whatever the frame rate (owner 2026-10-21: "I've been killed by boxes and above 60fps a tank will softlock because of the door not being opened"; cod3_physics_hz, 0 = the game's own one step a frame; campaign; game/physics_step.cpp) and the native Windows build links again (binds.cpp no longer reads ImGui's GImGui through imgui_internal.h's inline helpers); 2.16.0: slider rows in the pause menu's Options (owner 2026-10-20: "the arrows should be next to the sliders and the sliders need to reflect the text value (this needs to be a textbox too)", "Every slider in the game menus", "please also make sure the menu scales"): sensitivity, volume, field of view, FOV scale, brightness and the AIM page's sizes and percentages show arrow, gauge, arrow and a number box to type into (Enter applies, Esc drops it, a click on the box starts typing), laid out from each row's arrows at any window size; the game's gauge bands no longer show through the sub pages (game/menu_slider.cpp, game/menu_fov.cpp); Pause > Options > AIM (owner: "One AIM page", "the crosshair menu needs a preview of the crosshair"): the custom crosshair with a live preview at the top right and the sensitivity of each weapon class from the hip and aiming (game/menu_aim.cpp; campaign); sensitivity per weapon class, 0-200% from the hip and aiming, for the mouse and the stick, per player in multiplayer (F2 > Controls; game/aim_sensitivity.cpp); Sticky Aim (the game's aim assist) 60 times a second at any frame rate, with the match rules sticky_aim and aim_slowdown (never stronger than the game's own) in F2 > Game > Server, shown only to the host (game/sticky_aim.cpp, ui/server_tab.cpp); 2.15.4: CoD4 mantling taken out (owner 2026-10-20: "remove mentions of mantling. I don't think we can do it."): the COD4 MANTLING rows (F2 > Game > Movement, Pause > Options > MOVEMENT OPTIONS, F2 > Game > Server), the settings cod3_cod4_mantle and alternate_movement_mantle and the climb itself are gone; the CoD4 style has three parts (sprint, speeds, jump tricks); the cod3mv preference keeps its four digits, the third unused, so builds before and after read each other (game/movement/rules.h); 2.15.3: no vibration for the first controller while the keyboard and mouse are in use, both programs (owner 2026-10-20: "Make sure if the user only has one person playing with keyboard and mouse vibration doesn't trigger despite it being on in settings. Be careful, this could effect splitscreen."): the game's speeds are kept and sent when the controller is used again; split-screen players 2-4 on their own controllers are never touched; cod3_rumble_with_keys lets it vibrate anyway (game/rumble.cpp); 2.15.2: F2 > Controls > Key bindings, both programs: while the keys call the game's actions, the controller button rows are hidden; only the movement rows (forward, back, strafe) stay; they all show when the keyboard plays as a controller (owner 2026-10-20: "if the user isn't using emulate controller for MNK remove access to the bind controller buttons"); 2.15.1: F2 > Controls > Key bindings, both programs: typed keys show in capitals and apply on Enter, on Save, when you click anywhere else or close F2 (owner 2026-10-20: "make sure the keybind touppers for the user", "It should interperet the value when the user says save or enter"); the controller rows are saved in the SDK's own spelling (SPACE -> Space, SHIFT+UP -> Shift+Up; game/keybinds/sdk_spelling.h); 2.15.0: FIELD OF VIEW and FOV SCALE in the multiplayer program's own menus (owner 2026-10-20: "The mp menus still need work", option rows chosen with the navigation): MULTIPLAYER OPTIONS > GAMEPLAY and Pause > OPTIONS in a match, like the campaign's rows, keys, pad and mouse (game/mp/options_mp.cpp); 2.14.0: depth of field and motion blur on or off, both programs (owner 2026-10-20: "Please add these as toggles", "needs to be in-game as well", "this needs to be able to apply within multiplayer as well"): cod3_depth_of_field / cod3_motion_blur in F2 > Video > Effects (both programs), the campaign's in-game Video Options page and the Play page, skipping only the game's own pass (game/post_effects.cpp); 2.13.0: vehicle keys of their own, rebindable, both programs (owner 2026-10-20: "the actions need to be re-bindable. avoiding emulating controller"): the tank's machine gun (MOUSE2) and turret align (R), a vehicle's gas (W), brake / reverse (S) and handbrake (SPACE), the view (V), answered where the vehicle reads them (ButtonAlias_Value and the view switch); no controller button is pressed for a vehicle's own controls, the jeep's included; on foot the same keys keep their own actions; movement rows a player changed carry over once (cod3_binds_version 3) (game/keybinds/binds.cpp, model.cpp; docs/KEYBINDS.md); 2.12.21: weapon offsets in multiplayer too (game/viewmodel.cpp in cod3mp, its gun placement sub_8245E3A8 in mp/config/campaign_map.tsv), F2 > Game > Weapon as a preset list and Right / Forward / Up sliders like the Crosshair tab; aiming down the sights never moves; 2.12.20: the multiplayer menus take the mouse and keyboard like the campaign's (every menu: front end, side and kit selection, pause pages, options, message boxes; in split screen only the keyboard player's), QUIT TO DESKTOP on the main menu and the pause pages with the game's Yes/No box, button prompts per player and per kind of controller (cod3_glyph_style auto, SDK patch 0067: each player sees their own pad's buttons); 2.12.19: weapon offsets with Counter-Strike 2's commands (viewmodel_offset_x/_y/_z, viewmodel_presetpos; F2 > Game > Weapon, game/viewmodel.h; campaign) and subtabs under F2 > Game; 2.12.18: the tank's machine gun fires with the keyboard again (owner 2026-10-20: a user couldn't fire it in the Polish missions): while a vehicle reads the controller itself (ButtonAlias_Value, campaign), keys press controller buttons as in an interaction (game/keybinds/binds.cpp); 2.12.17: opening behind other windows (start_in_background, SDK patch 0063) is a launch option only (owner 2026-10-20): gone from F2 and the Play page; --start_in_background=true on the command line or in Extra arguments; a value saved earlier is ignored (game/relaunch.h); 2.12.16: tan runs as native code (game/crt_math_native.cpp, cod3_native_math: Cody and Waite's tan and its rounding helper written out, the same operations in the same order, its constants read from the game's memory; only in round-to-nearest, the mode it sets for itself; NaN, infinite and too large arguments and denormal remainders left to the game's code, which sets errno for them; 3,000 arguments compared with the game's code at every start, with the rounding and flush state each call leaves; both programs); 2.12.15: FMOD's connection mix runs as native code too (game/fmod_mix_native.cpp, cod3_native_fmod_mix: every path by output and input count, with the kernels through their native code; a ramp in progress stays on the game's code, whose ramp and kernels are native; the flush left off as the code's saved-register restore leaves it; 400 cases compared at the first call, every case from a random flush mode); 2.12.14: FMOD's ramped matrix mix and its ramp setup run as native code too (game/fmod_mix_native.cpp, cod3_native_fmod_mix: the mix used while a sound's volume or pan changes, every level stepped every frame, and the steps worked out when the levels are set; the same operations in the same order, 200 cases each compared with the game's code at the first call and its first calls in play); 2.12.13: FMOD's four mix kernels run as native code (game/fmod_mix_native.cpp, cod3_native_fmod_mix: mono or stereo into stereo, mono or 6 channels into 6; the VMX groups and single frames as the game's code does them, the denormal flush switched the same way; 200 cases of each compared with the game's code at the first call, its first 16 calls and 1 in 2048 after; cod3_native_resampler_report and cod3_native_fmod_mix_report also from the ~ console); 2.12.12: FMOD's resampler runs as native code (game/fmod_resampler_native.cpp, cod3_native_resampler: all 13 versions of its loop, each with the game's own rounding order and the VMX versions' denormal flush; a float source with a NaN or an infinity left to the game's code; 160 cases of each version compared with the game's code at the first call, its first 16 calls in play too; both programs); 2.12.11: pow runs as native code (game/crt_math_native.cpp, cod3_native_math: Cody and Waite's pow and the five helpers it calls written out, the same operations in the same order, its table read from the game's memory; it never sets errno; NaN arguments left to the game's code; about 5,700 argument pairs compared with the game's code at every start; both programs); 2.12.10: a level change inside the program no longer breaks the game's memory at the trees (game/speedtree_fix.cpp: SpeedTree's release ran twice for every tree and released index buffers that were never made; now each is released once and only those made; both programs); a check of the game's C heap for finding what damages it (game/heap_check.cpp, cod3_heap_check, command line only, campaign); 2.12.9: a crash on Linux is logged as on Windows (game/watchdog.cpp: a last-chance fault logger installed after the SDK's guest memory handler: the fault, the game function it is in from the unwind tables and the generated guest-to-host table, the crashed guest thread's registers and guest call stack, the host call stack with game function names; the Windows crash log names game functions too; cod3_test_crash_logger N, command line only, checks it); 2.12.8: exp and log run as native code (game/crt_math_native.cpp, cod3_native_math: the same operations in the same order, their constant tables read from the game's memory; neither touches errno; exp of a NaN left to the game's code; compared with the game's code at every start; both programs); 2.12.7: the rest of the C runtime's small string and character functions run as native code (game/crt_native.cpp: _strnicmp, strrchr, strncat, memchr, strcspn, _strlwr, _strupr; game/crt_math_native.cpp: isdigit, isspace, isalnum; what their error checks catch stays on the game's code; compared with the game's code at every start; both programs); 2.12.6: atoi, strtol and strtoul run as native code (game/crt_strtol_native.cpp, cod3_native_strtol: the game's own ctype table, values that would set errno left to the game's code; 4,000 random strings compared with the game's code at every start; both programs); 2.12.5: the C runtime's formatted output engine under sprintf and _vsnprintf runs as native code (game/crt_printf_native.cpp, cod3_native_printf: the game's own format table drives a native state machine; floating point and wide conversions, %n, file streams and output that wouldn't fit stay on the game's code; 2,500 random formats compared with the game's code at every start, cod3_native_printf_test N for more; both programs); 2.12.4: the C runtime's math and character functions run as native code (game/crt_math_native.cpp, cod3_native_math: sin, cos, atan, atan2, asin, acos, fmod, floor, ceil, _fpclass, _sptype, _copysign, tolower, toupper, isalpha; the same operations in the same order, NaN-making arguments left to the game's code, 3,000 arguments each compared with the game's code at every start, cod3_native_math_test N for more; both programs); 2.12.3: FMOD's SFX reverb runs as native code, its kernel and its read callback (game/fmod_native.cpp, cod3_native_fmod: the first 16 calls compared with the game's code byte for byte, then 1 call in 2048; a kernel call about 17 us instead of 80-100 on the owner's PC; both programs), the level archives' LZO1X decompressor too (game/lzo_native.cpp, cod3_native_lzo: the first 32 blocks decoded both ways and compared, then 1 in 256), and a restarted XMA sound puts its decoder back instead of reopening it (SDK 0066, xma_restart_without_reopen: the first 24 restarts decoded both ways and compared); 2.12.2: the string functions too (_stricmp, strncmp, strcpy, strncpy, strchr, strstr) and in multiplayer as well (cod3mp: the same file, checked against its own copies at every start); cod3_profile from the ~ console and cod3_autoexec; 2.12.1: the game's memcpy, memset, memmove and XMemCpy run as native code where that does exactly what its own code does (game/crt_native.cpp: checked against the game's code at every start, cod3_native_crt; campaign); 2.12.0: each fastfile's header says which game it is from (c3w/fastfiles.py): other games' fastfiles in a World at War folder are named and left out of the rip, another game's Xbox 360 disc or custom map is refused; 2.11.1: the SDK fork's download is asked at the start of a build with the other downloads, not midway (a "no" means the official SDK + patch files, not asked again); 2.11.0: the SDK comes from the project's own fork (github.com/SirCarls/COD3-rexglue-sdk, branch cod3, the commit in patches/fork.json) with the official SDK + patch files as the backup, which gives the same SDK (tools/sdk_fork.py checks it); 2.10.23: resolved pictures copied straight into their textures by default (SDK 0062, vulkan_resolve_into_textures on: about 10 fewer texture loads a frame, 7-32% less graphics-card work), also at picture sizes that aren't multiples of 8 (a smaller render percent, a 1366x768 screen); 2.10.22: the Linux version's plain bin/ folder is a More options box (the AppImage stays the default; launchers for both, the other layout's leftovers removed), the FidelityFX SDK (FSR 2 / 3) off unless ticked, Build no longer highlighted once the game is built; 2.10.21: the graphics card's time a frame and by kind on the perf line (SDK 0055, 0058) and every texture load counted with its bytes (0060); the draw constants bound once per buffer page (0054, on), copied in runs (0057), a draw's textures compared with the last set first (0059): +3% to +11% fps on 2 cores; the write-watch page check fast on Linux 5.14-6.10 too (0053); resolved pictures copied straight into their textures (0062, vulkan_resolve_into_textures, off for now: 21-26% less graphics-card work); profiler: "waits for a core"; 2.10.20: F2 > Output scaling no longer offers AMD FSR 2 / 3 (no depth or motion from the game); 2.10.19: the game can start behind the window in use (Play page / F2 "Start behind other windows", --start_in_background=true; SDK 0063) and AMD CAS / FSR 1 are in every build, Linux too (SDK 0064); 2.10.18: keys call the game's own actions (both programs): fire, aim, use and reload apart, grenades, stance, lean, weapons ... each on a key of its own, the controller unchanged (docs/KEYBINDS.md); 2.10.17: sounds no longer play twice: the LFE slot's copy of the rear channels dropped on 6-channel outputs (cod3_audio_lfe), the ends of XMA sounds no longer replayed and the game's audio callback paced like the console's hardware (SDK 0061); 2.10.16: multiplayer: the keyboard's grenade keys follow its controller layout (SDK 0056), the campaign's controls kept over the profile's saved ones at a switch, one crosshair choice for both programs; 2.10.15: readback_resolve full without the GPU thread waiting at each resolve (SDK 0050: +6% to +22% fps in full, level with fast); 2.10.14: the GPU emulation no longer waits for the global lock behind /proc/self/maps reads in the write-watch fault handler (SDK 0052, Linux 6.11+: +21% to +71% fps in the levels that waited most); profiler: a sampling thread instead of the CPU-time timer, the render job and Direct3D wait reasons, a verdict for the lock; 2.10.13: CoD4 bounces only for a jump falling onto a steep slope (no lift walking up an uneven incline); the sound output follows a switch of the system's default while playing (SDK 0051); 2.10.12: the CoD4 movement style moves in CoD4 PC's 125 fps steps (its air strafing and jump height) at any frame rate; 2.10.11: sprint in the campaign (hold/toggle) and the optional CoD4 movement style, binoculars on a key of their own (B); 2.10.10: HDR10 output (SDK 0044: BT.2020, PQ, subtle highlights; F2 > Video > Colors); 2.10.9: aspect ratio: custom shapes from 4:3, "Match the render resolution", F2 dropdowns fixed, Letterbox off planned as stretched; 2.10.8: the campaign's port features in multiplayer (cod3mp: frame limit, FOV, crosshair, F2, console, cheat guard, screenshots; tools/mp_aliases.py), clean launch path back to the campaign (SDK 0043); 2.10.7: the game is collected when it ends (no "ghost" left by the launcher); 2.10.6: pause menu BRIGHTNESS, clickable menu arrows and gauges; 2.10.5: readback copies only what the CPU reads (SDK 0049), Direct3D waits by reason; 2.10.4: HD textures on/off screenshot pair (cod3_hd_compare); 2.10.3: debug screenshots of the game's own picture; 2.10.2: texture descriptor sets reused (SDK 0048), profiler: what runs under the global lock; 2.10.1: window paint pipeline kept (SDK 0046), register writes (0047), profiler callers; 2.10.0: settings: the last change wins (SDK 0042, Play page); 2.9.1: the game's job wait sleeps, global lock spin (0045), automatic profiles; 2.9.0: QTE spinner, decomp trace version (--trace-build); 2.8.0: regional discs, console language, F2 picture colors; [voice] 2.7.0: voices from another disc
SDK_REPO = pinned_sources.SDK.addresses[0]
SDK_COMMIT = pinned_sources.SDK.commit   # ReXGlue v0.10.0
# The project's own copy of the SDK (owner 2026-10-19: "fork rexglue and work
# myself"): the official commit above with every SDK patch as a commit, on the
# fork's cod3 branch. patches/fork.json names the fork commit and the patch
# files it holds. Builds take that commit, plus any patch file it doesn't hold
# yet; when the fork can't be fetched, or a patch file it holds was changed
# since, they take the official commit plus every patch file instead, which
# gives the same tree (tools/sdk_fork.py checks that before a pin moves).
FORK_FILE = "fork.json"
_GITHUB_REPO_URL = re.compile(r"^https://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+\.git$")
_COMMIT_ID = re.compile(r"^[0-9a-f]{40}$")

# default.xex of "Call of Duty 3 (USA, Europe)". The recomp's hooks are tied
# to this exact build, so other versions would compile into a broken game.
# The campaign's default.xex of each disc the recomp builds. The German and the
# French/Spanish/Italian discs carry the same program (the decrypted image and
# the 15 level DLLs are byte for byte the USA/Europe disc's; only the XEX
# wrapper differs: docs/X360_FAMILY.md), so every hook matches them too.
KNOWN_XEX = {"681724c40e250e584e6585dd903e05afa00a8634": "Call of Duty 3 (USA, Europe)",
             "52447cb4189bc4168e71324255e9e7acf5495eb8": "Call of Duty 3 (Germany)",
             "6f9247bb74c4006632a8556dcd1d41332139ff83": "Call of Duty 3 (Europe: French, Spanish, Italian)"}
# The French/Spanish/Italian disc has no English speech: the game takes its
# language from the console language, which Game settings > Language > Voices sets.
XEX_PICKS_LANGUAGE = {"6f9247bb74c4006632a8556dcd1d41332139ff83"}
LEVELS = ["blkbrn", "chambois", "credits", "crssrds", "falaise", "forest", "fuelplnt", "hostage", "island",
          "laison", "mace2", "mayenne", "nightd", "saint_lo", "stbert"]
RECOMP_FILES = ["default.xex"] + [f"sp/{lvl}/{lvl}.dll" for lvl in LEVELS]
# The multiplayer program, recompiled next to the campaign as cod3mp
# (recomp/mp/, docs/MULTIPLAYER.md). Its hooks are tied to this exact build
# too; with another (or none) the campaign is built alone.
MP_XEX = "codmp_xenonf.xex"
KNOWN_MP_XEX = {"907985e2f1bdea255b52226ef39acf627c2d7ffc": "Call of Duty 3 (USA, Europe) multiplayer"}

WORK_NEEDED_RECOMP = 7 * 1024 ** 3   # SDK checkout + build, generated code, objects
WORK_NEEDED_RIPPER = 1 * 1024 ** 3   # the ripper's build, unpacked WaW discs
# The decomp trace version (docs/DECOMP_TRACE.md): its own build folder next
# to the normal one, packed into <output>/bin-trace/.
TRACE_BUILD_DIR = "trace"
TRACE_BIN_DIR = "bin-trace"
WORK_NEEDED_TRACE = 2 * 1024 ** 3    # its objects (the translated code is shared)
BINARIES_SIZE = 600 * 1024 ** 2      # the recompiled game in the output
RIPPED_SIZE = 4 * 1024 ** 3          # ripped CoD3 + WaW data (whole disc: textures as DDS + PNG)
# With the waifu2x option: data/cod3/textures_upscaled (the ripped PNGs at the
# chosen scale), plus data/cod3/hd_textures, the same textures compressed for
# the game. Both grow with the square of the scale; these are the sizes at 1x.
# The pack is an estimate, about a third of the PNGs: DXT1 / DXT5 / ATI2
# store 0.5-1 byte per texel where the PNGs take roughly 2-4, the mip levels
# add a third, and the few uncompressed 32-bit textures take more.
UPSCALED_PNG_SIZE_1X = 768 * 1024 ** 2
HD_PACK_SIZE_1X = 256 * 1024 ** 2


def upscaled_png_size(scale: int) -> int:
    return UPSCALED_PNG_SIZE_1X * scale * scale


def hd_pack_size(scale: int) -> int:
    return HD_PACK_SIZE_1X * scale * scale


def upscaled_size(scale: int) -> int:
    """Disk space the upscaled copies and the HD pack take at `scale`."""
    return upscaled_png_size(scale) + hd_pack_size(scale)

# Output folder layout.
COD3_DATA = Path("data") / "cod3"
LOGS = Path("logs")             # setup logs, kept after the build
KEEP_LOGS = 10

# [acct2-decomp] 2026-11-05 (owner): the SDK is always built without AMD's
# FidelityFX SDK; AMD CAS and FSR 1 need no download and are in every build
# (SDK patch 0064).


# The Linux version is one AppImage by default; More options can make it a
# plain bin/ folder instead (owner 2026-10-19). Each layout gets its own
# launchers, and a build made one way removes what an earlier build made the
# other way, so no launcher or Play button starts an old game.
APPIMAGE_NAME = "CoD3-x86_64.AppImage"
LINUX_LAUNCHERS = (("cod3", "Call of Duty 3.sh"), ("cod3mp", "Call of Duty 3 Multiplayer.sh"))
_LAUNCHER_HEAD = '#!/bin/sh\ncd "$(dirname "$0")"'
# [missing-deps] 12-23: a plain bin/ folder's launcher carries the start check and is about 4 KB (was one line);
# the AppImage's is about 1.6 KB (packaging.appimage_start_sh)
OWN_LAUNCHER_IS_UNDER_BYTES = 8192


def linux_launcher(program: str, appimage: bool, image: str = APPIMAGE_NAME, selector: str = "COD3_PROGRAM") -> str:
    """The text of a launcher script next to the game that starts `program`
    (cod3 or cod3mp): from bin/, or from the AppImage, which picks the program
    by COD3_PROGRAM (its AppRun). Without FUSE the AppImage starts from its
    unpacked copy beside it (packaging.appimage_start_sh), as the Play page
    starts it. [pkg-1215] The other games' launchers name their own AppImage
    (`image`) and the variable its AppRun reads (`selector`,
    packaging.AppImageSpec)."""
    if not appimage:
        return (f'{_LAUNCHER_HEAD} || exit 1\n' + START_CHECK.shell_function()     # [missing-deps]
                + START_CHECK.guarded_start(f"./bin/{program}", '"$(basename "$0" .sh)"'))
    return (f'{_LAUNCHER_HEAD} || exit 1\n'
            + packaging.appimage_start_sh() +
            f'{selector}={program}; export {selector}\n'
            f'start_appimage "$PWD/{image}" "$@"\n')


def is_own_launcher(path: Path) -> bool:
    """Whether `path` is a launcher script this tool wrote (small, and starts
    the way linux_launcher's do)."""
    try:
        return path.is_file() and not path.is_symlink() and path.stat().st_size < OWN_LAUNCHER_IS_UNDER_BYTES and \
            path.read_text(encoding="utf-8", errors="replace").startswith(_LAUNCHER_HEAD)
    except OSError:
        return False


def stale_linux_files(out: Path, appimage: bool) -> List[Path]:
    """The other layout's game in the output folder, left by a build made the
    other way: with the AppImage, the programs and libraries in bin/ (cod3,
    cod3mp, *.so; never the Windows version's .exe and .dll that a Windows PC
    puts there); with bin/, the AppImage. Plain files only."""
    if appimage:
        bindir = out / "bin"
        if not bindir.is_dir() or bindir.is_symlink():
            return []
        return sorted(f for f in bindir.iterdir()
                      if f.is_file() and not f.is_symlink()
                      and (f.name in ("cod3", "cod3mp", packaging.WINDOW_ICON_NAME) or f.name.endswith(".so") or ".so." in f.name))
    old = out / APPIMAGE_NAME
    return [old] if old.is_file() and not old.is_symlink() else []


# [acct2-bro] 2026-11-22 (owner 11-21 23:49 "Please fix the vulkan issue. It shouldn't be able to ship without
# the native renderer."): the CMake names the native renderer's glslc is looked up by in Call of Duty 3's
# build (FindVulkan's, ngl_vk/CMakeLists.txt's, recomp/CMakeLists.txt's); given, CMake takes it and doesn't
# search.
NGL_VK_GLSLC_NAMES = ("Vulkan_GLSLC_EXECUTABLE", "NGL_VK_GLSLC", "COD3_NGL_VK_GLSLC")


def system_glslc() -> Optional[Path]:
    """[acct2-bro] 2026-11-22: this PC's own glslc: on PATH, or the Vulkan SDK's (%VULKAN_SDK%\\Bin), which its
    installer may leave off PATH; None without one (every Windows PC without the Vulkan SDK)."""
    found = shutil.which("glslc")
    if found:
        return Path(found)
    sdk = os.environ.get("VULKAN_SDK")
    for sub in ("Bin", "bin") if sdk else ():
        p = Path(sdk) / sub / exe_name("glslc")
        if p.is_file():
            return p
    return None


def ngl_vk_glslc_args(glslc: Optional[Path], names: Sequence[str] = NGL_VK_GLSLC_NAMES) -> List[str]:
    """[acct2-bro] 2026-11-22: CMake's -D options that give the build `glslc` under each of its names."""
    if not glslc:
        return []
    path = Path(glslc).as_posix()
    return [f"-D{name}={path}" for name in names]


@dataclass
class BuildOptions:
    cod3_source: str = ""          # Call of Duty 3 .iso, or a folder already extracted from it
    # World at War: a Steam folder, when given, is the only source used.
    # Otherwise `waw_alternative` picks the Xbox 360 image or the PC disc.
    waw_steam: str = ""
    waw_xbox360: str = ""
    waw_pc_disc: str = ""
    waw_alternative: str = waw.XBOX360
    # Official PC patch downloads with map packs (DLC), for the discs, which
    # lack them. Not used with a Steam folder, which has every map pack.
    waw_map_packs: List[str] = field(default_factory=list)
    output_dir: str = ""
    work_dir: str = ""
    jobs: int = 2
    build_recomp: bool = True      # the playable recompiled CoD3 (needs a C++ toolchain, 30-120 min)
    # Which versions of the game to build, whatever system this is: on Linux
    # the Windows one is cross-compiled (llvm-mingw); on Windows the Linux one
    # is built inside WSL 2 (c3w/wsl.py). By default, this system's own.
    build_linux: bool = IS_LINUX   # Linux version: CoD3-x86_64.AppImage
    build_windows: bool = IS_WINDOWS   # Windows version: cod3.exe (+ the Windows ripper on Linux)
    appimage: bool = True          # the Linux version as one AppImage (the default), else a plain bin/ folder
    binaries_only: bool = False    # internal (the build inside WSL): only the game, no rips
    cleanup: bool = True
    keep_sdk: bool = False         # keep the built SDK + downloaded tools for faster rebuilds
    # [acct2-decomp] 2026-11-05 (owner 10:31: "Make this tracy setting a toggle within the setup tool"): the SDK
    # with the Tracy profiler (TracyClient). Off by default: only the SDK's own non-Release builds use it, and an
    # antivirus (a user's Kaspersky) deleted its DLL during the build. A change rebuilds the SDK.
    tracy: bool = False
    install_deps: bool = True
    # Optional: the ripped CoD3 textures upscaled with waifu2x (1x, 2x or 4x)
    # into data/cod3/textures_upscaled (c3w/upscale.py), then packed for the
    # playable game into data/cod3/hd_textures. Uses the graphics card.
    upscale_textures: bool = False
    upscale_model: str = upscale.DEFAULT_MODEL
    upscale_noise: int = upscale.DEFAULT_NOISE
    upscale_scale: int = upscale.DEFAULT_SCALE
    # [acct2-main] The upscaled copies are deleted before upscaling, so every
    # texture is made again (upscale.rebuild_overrides; Textures > Rebuild).
    upscale_from_scratch: bool = False
    force_unknown_iso: bool = False
    skip_dep_check: bool = False   # advanced: build even if detection reports something missing
    # Also the decomp trace version of this system's game (docs/DECOMP_TRACE.md):
    # notes which game functions run and who calls them, for mapping unnamed
    # ones; built in its own folder into <output>/bin-trace/ (the normal game is
    # unchanged). About doubles the compile time.
    trace_build: bool = False
    # A repair (c3w/repair.py): only the steps named here (Step.key) run,
    # plus the steps they need (STEP_NEEDS) and those in ALWAYS_STEPS. Empty
    # (a normal build): every step runs.
    only_steps: List[str] = field(default_factory=list)


@dataclass
class Step:
    title: str
    func: Callable[[], None]
    key: str = ""   # a short name for BuildOptions.only_steps


# What each step needs done first in the same run (for a repair, which runs
# only some steps): the ripper for anything that rips or packs, the game
# files for a rip or a compile, the translated code for the game builds.
STEP_NEEDS = {
    "rip_cod3": ("ripper", "assets"), "upscale": (), "hd_pack": ("ripper",), "user_pack": ("ripper",),
    "waw": ("ripper",), "recompile": ("sdk", "assets"), "package": ("recompile",),
    "windows": ("recompile",), "linux_wsl": ("assets",), "trace": ("recompile",),
}
# Steps every run has (the tools step only when another step uses tools).
ALWAYS_STEPS = ("inputs", "finish", "cleanup")
NO_TOOLS_STEPS = ("inputs", "assets", "finish", "cleanup")


class Pipeline:
    def __init__(self, opts: BuildOptions, log: Log, cancel: threading.Event,
                 on_step: Optional[Callable[[int, int, str], None]] = None):
        self.o = opts
        self.log = log
        self.cancel = cancel
        self.runner = Runner(log, cancel)
        # A failed command's error says what to do when the cause is known.
        # [acct2-bro] 2026-11-22 and whose it is: a compile or link error in the code is the setup tool's
        # (c3w/build_failure.py), so nobody builds again with fewer threads hoping it goes away
        self.runner.failure_hint = self._failure_hint
        self.on_step = on_step or (lambda i, n, t: None)
        self.tool_root = Path(__file__).resolve().parent.parent
        self.template = self.tool_root / "recomp"
        self.patches = self.tool_root / "patches"
        self.out = resolved(Path(opts.output_dir))
        self.work_real = resolved(Path(opts.work_dir))
        self.work = self.work_real   # becomes a space-free link to it in run(), when needed
        self.tools_dir = self.work / "tools"
        self.cod3_src = resolved(Path(opts.cod3_source)) if opts.cod3_source else None
        self.waw, self.waw_notes = waw.choose_source(opts.waw_steam, opts.waw_xbox360, opts.waw_pc_disc,
                                                     opts.waw_alternative)
        if self.waw.path:
            self.waw.path = resolved(self.waw.path)
        self.map_packs = [resolved(Path(p)) for p in opts.waw_map_packs if p.strip()]
        self.assets = self.out / "assets"
        self.tc: Optional[deps.Toolchain] = None
        self.rip: Optional[Path] = None
        self.exe_rel: Optional[str] = None           # this system's version (bin/ or the AppImage)
        self.windows_exe_rel: Optional[str] = None   # cross-built on Linux
        self.trace_exe_rel: Optional[str] = None     # the decomp trace version (bin-trace/)
        self.linux_exe_rel: Optional[str] = None     # built in WSL on Windows
        self.used_wsl = False
        self.waw_ripped = 0
        self._reusable: Optional[tuple] = None   # see _reusable_rip
        self._prebuilt_ok: Optional[bool] = None   # see _prebuilt_rip_works
        self._source_xex_sha1: Optional[str] = None   # [acct2-decomp] 2026-11-21 see _cod3_xex_sha1
        # The game's files each version was packed with this run, relative to
        # the output folder ("linux" / "windows"), for the record (finish).
        self.packed: dict = {}
        self.windows_kit: Optional[WindowsKit] = None   # what a Windows version is made with; _windows_sdk sets it

    # ------------------------------------------------------------------
    @property
    def protected(self) -> List[Path]:
        return [p for p in (self.cod3_src, self.waw.path, self.out, *self.map_packs) if p]

    @property
    def native(self) -> bool:
        """This system's own version is wanted."""
        return self.o.build_recomp and (self.o.build_linux if IS_LINUX else self.o.build_windows)

    @property
    def cross_windows(self) -> bool:
        """The Windows version, cross-compiled on Linux."""
        return self.o.build_recomp and IS_LINUX and self.o.build_windows

    @property
    def wsl_linux(self) -> bool:
        """The Linux version, built inside WSL on Windows."""
        return self.o.build_recomp and IS_WINDOWS and self.o.build_linux

    @property
    def repairing(self) -> bool:
        """Only some steps run (BuildOptions.only_steps; c3w/repair.py)."""
        return bool(self.o.only_steps)

    def _wanted_steps(self) -> set:
        """The step keys a repair runs: the ones asked for and what they need."""
        wanted = set(self.o.only_steps) | set(ALWAYS_STEPS)
        todo = list(wanted)
        while todo:
            for need in STEP_NEEDS.get(todo.pop(), ()):
                if need not in wanted:
                    wanted.add(need)
                    todo.append(need)
        if wanted - set(NO_TOOLS_STEPS):
            wanted.add("tools")
        return wanted

    def _runs(self, key: str) -> bool:
        """Whether this run includes the step `key` (always, in a normal build)."""
        return not self.repairing or key in self._wanted_steps()

    def steps(self) -> List[Step]:
        steps = [Step("Checking inputs", self.preflight, "inputs"), Step("Tools", self.dependencies, "tools"),
                 Step("Call of Duty 3 game files", self.cod3_assets, "assets")]
        if not self.o.binaries_only:
            steps += [
                Step("Ripper", self.ripper, "ripper"),
                Step("Ripping Call of Duty 3", self.rip_cod3, "rip_cod3"),
            ]
            if self.o.upscale_textures:
                steps.append(Step("Upscaling textures (waifu2x)", self.upscale_textures, "upscale"))
            # A repair can pack the textures again without upscaling.
            if self.o.upscale_textures or "hd_pack" in self.o.only_steps:
                steps.append(Step("HD texture pack", self.hd_texture_pack, "hd_pack"))
            steps.append(Step("User texture pack", self.user_texture_pack, "user_pack"))
            steps.append(Step("World at War", self.rip_waw, "waw"))
        # The Windows cross build runs the Linux SDK's code translator, so it
        # needs the SDK and the translated code even without the Linux game.
        if self.native or self.cross_windows:
            steps += [
                Step("ReXGlue SDK", self.sdk, "sdk"),
                Step("Recompiling Call of Duty 3" if self.native else "Translating Call of Duty 3's code",
                     self.recompile, "recompile"),
            ]
        if self.native:
            steps.append(Step("Packaging", self.package, "package"))
            if self.o.trace_build:
                steps.append(Step("Decomp trace version", self.trace_game, "trace"))
        if self.cross_windows:
            steps.append(Step("Windows version (cod3.exe)", self.windows_game, "windows"))
        if self.wsl_linux:
            steps.append(Step("Linux version (AppImage, built in WSL)", self.linux_in_wsl, "linux_wsl"))
        if not self.o.binaries_only:
            steps.append(Step("Finishing", self.finish, "finish"))
        steps.append(Step("Cleaning up", self.cleanup, "cleanup"))
        if self.repairing:
            wanted = self._wanted_steps()
            steps = [s for s in steps if s.key in wanted]
        return steps

    @property
    def game_name(self) -> str:
        return "Call of Duty 3"

    @property
    def game_folder(self) -> Path:
        """Where the game this run builds is started from: its launchers, its record and BUILD RESULT.txt."""
        return self.out

    def run(self) -> None:
        # Only a folder the tool can call its own: the cleanup empties it.
        claim_work_dir(self.work_real)
        self.work_real.mkdir(parents=True, exist_ok=True)
        result = BuildResult(self.game_name, self.game_folder, self.work_real, self.log)
        self.on_step = result.follow(self.on_step)
        with result.recording():
            self._build()

    def _build(self) -> None:
        self.work = build_path(self.work_real)
        self.tools_dir = self.work / "tools"
        self._start_log()
        # The setup tool's and the PC's versions first, so a log alone tells
        # what the build ran on (bug reports scrub user and computer names).
        self.log.info("\n".join(pc_check.system_lines()))
        if self.work != self.work_real:
            self.log.info(f"Work folder {self.work_real} has spaces or is long; the build reaches it through "
                          f"the link {self.work}.")
        self._log_options()   # [acct2-ocr] 2026-11-22 the details: what this build was asked to do
        # [waw-decomp/speed1] 2026-11-23: no more compiler jobs than the free memory holds (c3w/build_speed.py)
        self.o.jobs = build_speed.jobs(self.o.jobs, self.log)
        steps = self.steps()
        self.log.debug(f"steps: {', '.join(s.key for s in steps)}")
        t0 = time.time()
        with BuildCaches(self.tools_dir).during_build():
            self._run_steps(steps)
        self._say_done((time.time() - t0) / 60)

    def _run_steps(self, steps: List[Step]) -> None:
        for i, step in enumerate(steps):
            if self.cancel.is_set():
                raise Cancelled()
            self.on_step(i, len(steps), step.title)
            self.log.step(f"[{i + 1}/{len(steps)}] {step.title}")
            self.log.debug(f"step {step.key}: free space: work {common.free_text(self.work_real)}, "
                           f"output {common.free_text(self.out)}")
            began = time.time()
            try:
                step.func()
            except Cancelled:
                self.log.debug(f"step {step.key} canceled after {time.time() - began:.0f} s")
                raise
            except BaseException as e:   # which step, how far in and with how much room, then on as before
                self.log.error(f"Step [{i + 1}/{len(steps)}] {step.title} failed after "
                               f"{time.time() - began:.0f} s (free space: work {common.free_text(self.work_real)}, "
                               f"output {common.free_text(self.out)}).")
                self.log.exception(e, f"step {step.key}")
                raise
            self.log.debug(f"step {step.key} done in {time.time() - began:.1f} s")
            if i == 0:
                self._keep_log_in_output()

    def _start_log(self) -> None:
        self.log.file = self.work_real / "setup.log"

    def _say_done(self, minutes: float) -> None:
        self.log.step(f"Done in {minutes:.0f} min. Everything is in {self.out}")
        if self.log.file:
            self.log.info(f"This log: {self.log.file}")

    def _log_options(self) -> None:
        """[acct2-ocr] 2026-11-22 every option of this build, as details (a log alone then says what was asked)."""
        try:
            import dataclasses
            fields = dataclasses.asdict(self.o) if dataclasses.is_dataclass(self.o) else vars(self.o)
        except Exception as e:   # noqa: BLE001 - only a log line
            self.log.debug(f"build options: not readable ({type(e).__name__}: {e})")
            return
        self.log.debug("build options:\n" + "\n".join(f"  {k} = {v!r}" for k, v in sorted(fields.items())))
        self.log.debug(f"tool folder {self.tool_root}; work {self.work_real}; output {self.out}; "
                       f"CoD3 source {self.cod3_src}; World at War {self.waw.path} "
                       f"({getattr(self.waw, 'kind', '?')})")

    def _keep_log_in_output(self) -> None:
        """After the inputs are checked, the log moves to <output>/logs/, so it
        survives the cleanup (the last few are kept)."""
        logs = self.out / LOGS
        try:
            logs.mkdir(parents=True, exist_ok=True)
            target = logs / time.strftime("setup-%Y%m%d-%H%M%S.log")
            if self.log.file and self.log.file.exists():
                self.log.close()
                shutil.copyfile(self.log.file, target)
                self.log.file.unlink()
            self.log.close()
            self.log.file = target
            for old in sorted(logs.glob("setup-*.log"))[:-KEEP_LOGS]:
                old.unlink()
        except OSError as e:
            self.log.warn(f"Couldn't keep the log in {logs} ({e}); it stays in the work folder.")

    # ------------------------------------------------------------------
    # 1. Inputs
    # ------------------------------------------------------------------
    def preflight(self) -> None:
        if self.o.build_recomp and not self.template.joinpath("CMakeLists.txt").exists():
            raise SetupError(f"The recomp template is missing ({self.template}). Keep the 'recomp' and 'patches' "
                             "folders next to the setup tool.")
        # The disc is read only when its files are taken out (always, except
        # in a repair that doesn't need them).
        needs_disc = self._runs("assets")
        if needs_disc and (not self.cod3_src or not self.cod3_src.exists()):
            raise SetupError("Choose the Call of Duty 3 .iso (or a folder extracted from it).")
        if not self.o.output_dir:
            raise SetupError("Choose an output folder.")
        # [setup-layout] 2026-11-24 (owner: "it should be portable."): the game keeps its files in this folder only
        from .game_settings import portable_problem
        problem = portable_problem(self.out)
        if problem:
            raise SetupError(problem)
        if host_triple() == "win-arm64":
            raise SetupError("This Python is the ARM64 one. The game is built for 64-bit x86 (x64), which Windows "
                             "on ARM runs through its emulation: start the setup tool with the x64 Python from "
                             f"{pc_check.PYTHON_ORG} instead (setup.bat installs that one). Not tested on ARM yet.")
        if host_triple() not in ("linux-amd64", "win-amd64"):
            raise SetupError(f"Unsupported system {host_triple()}: the build supports 64-bit x86 Linux and Windows.")
        if self.native and self._runs("package"):
            common.refuse_running("Call of Duty 3", self.out / "bin")

        # Where things go must not collide with the inputs.
        if self.cod3_src and self.cod3_src.is_dir() and self.cod3_src != self.assets \
                and overlaps(self.cod3_src, self.out) and not is_within(self.cod3_src, self.out):
            raise SetupError("The output folder can't be inside the extracted CoD3 folder.")
        for p in self.protected:
            if overlaps(self.work, p):
                raise SetupError(f"The work folder {self.work} overlaps {p}. Pick a separate work folder "
                                 "(it is deleted at the end).")
        if self.waw.path and self.waw.path.is_dir() and overlaps(self.out, self.waw.path):
            raise SetupError("The output folder and the World at War folder can't contain each other.")

        if needs_disc:
            self._check_cod3_source()

        if self.o.build_recomp and not (self.o.build_linux or self.o.build_windows):
            raise SetupError("Tick at least one version of the game to build (Linux and/or Windows), or untick "
                             "'Also build the playable Call of Duty 3'.")
        if self.o.binaries_only:
            self.out.mkdir(parents=True, exist_ok=True)
            return
        if self.wsl_linux and not self.native:
            # The Linux version is the only one asked for: say now if WSL isn't
            # ready, not after the rips.
            from . import wsl as wsl_mod
            wsl_mod.Wsl(self.runner, self.log, self.cancel).check()

        # World at War, by the source rule (only when it is ripped this time).
        if self._runs("waw"):
            for note in self.waw_notes:
                self.log.info(note)
            ok, msg = waw.check_source(self.waw)
            if not ok:
                raise SetupError(f"World at War ({waw.KIND_LABELS[self.waw.kind]}): {msg}")
            self.log.info(f"World at War source: {self.waw.label}. {msg}")
            if self.waw.kind not in (waw.STEAM, waw.NONE):   # only the discs use them
                for p in self.map_packs:
                    if not p.is_file():
                        raise SetupError(f"Map pack download not found: {p}")

        # Disk space (a repair counts only the steps it runs).
        need_out = (RIPPED_SIZE if self._runs("rip_cod3") else 0) + (BINARIES_SIZE if self.o.build_recomp else 0)
        if self.o.upscale_textures and not self.o.binaries_only and self._runs("upscale"):
            # [setup-layout] 2026-11-24 less what earlier builds' copies and pack already take (they are kept,
            # replaced in place, or deleted first by "Upscale every texture again"): a second build at 4x asked
            # for another ~16 GB free and could refuse to start on a disk that had room.
            have = sum(g.size for g in upscale.generated(self.out)) if self.out.is_dir() else 0
            need_out += max(0, upscaled_size(upscale.Settings(scale=self.o.upscale_scale).validated().scale) - have)
        if needs_disc and not (self.assets.exists() and (self.assets / "default.xex").exists()):
            need_out += self._cod3_size()
        # One SDK + game build per version made (the Windows cross build and
        # the WSL build each add their own, plus their toolchain / Ubuntu).
        builds = int(self.native or self.cross_windows) + int(self.cross_windows) + int(self.wsl_linux)
        need_work = (WORK_NEEDED_RIPPER if self._runs("ripper") else 0) + WORK_NEEDED_RECOMP * builds
        need_out += BINARIES_SIZE * max(0, int(self.cross_windows) + int(self.wsl_linux))
        if self.native and self.o.trace_build and self._runs("trace"):
            need_work += WORK_NEEDED_TRACE
            need_out += BINARIES_SIZE
        free_out, free_work = free_space(self.out), free_space(self.work)
        self.log.info(f"Output: {self.out}  (needs ~{human(need_out)}, {human(free_out)} free)")
        self.log.info(f"Work:   {self.work}  (needs ~{human(need_work)}, {human(free_work)} free)")
        same_disk = _same_device(self.out, self.work)
        if same_disk and free_out < need_out + need_work:
            raise SetupError(f"Not enough disk space: need ~{human(need_out + need_work)}, "
                             f"{human(free_out)} free.")
        if free_out < need_out:
            raise SetupError(f"Not enough space in the output folder: need ~{human(need_out)}.")
        if free_work < need_work:
            raise SetupError(f"Not enough space in the work folder: need ~{human(need_work)}.")
        if " " in str(self.work):
            self.log.warn("The work folder path contains spaces; some build tools dislike that.")
        self.out.mkdir(parents=True, exist_ok=True)

    def _check_cod3_source(self) -> None:
        """Which CoD3 build the source is, and that it has the files needed."""
        xex_sha1 = self._cod3_xex_sha1()
        name = KNOWN_XEX.get(xex_sha1)
        if name:
            self.log.info(f"Game: {name} (default.xex {xex_sha1[:12]}...)")
            if xex_sha1 in XEX_PICKS_LANGUAGE:
                self.log.info("This disc speaks French, Spanish or Italian, whichever the console language is: "
                              "pick it with Voices on the Play page (Game settings > Language). With English or the "
                              "game's own the soldiers most likely have no voices, since the disc has no English "
                              "speech.")
        elif self.o.force_unknown_iso:
            self.log.warn(f"Unknown default.xex ({xex_sha1}); continuing because 'force' is on. "
                          "Expect build errors or crashes.")
        else:
            raise SetupError(disc_programs.other_edition("cod3", "default.xex", xex_sha1))
        # The recomp needs the executables; ripping needs the sp/ archives.
        missing = self._cod3_missing_files() if self.o.build_recomp else []
        if missing:
            raise SetupError("Game files missing from the CoD3 source: " + ", ".join(missing))

    def _cod3_xex_sha1(self) -> str:
        assert self.cod3_src
        # [acct2-decomp] 2026-11-21: read once a run (the inputs check, then cod3_assets).
        if self._source_xex_sha1 is not None:
            return self._source_xex_sha1
        if self.cod3_src.is_dir():
            xex = self.cod3_src / "default.xex"
            if not xex.exists():
                raise SetupError(f"No default.xex in {self.cod3_src}.")
            self._source_xex_sha1 = sha1_file(xex)
        else:
            with XisoImage(self.cod3_src) as img:
                self._source_xex_sha1 = hashlib.sha1(img.read("default.xex")).hexdigest()
        return self._source_xex_sha1

    def _cod3_missing_files(self) -> List[str]:
        assert self.cod3_src
        if self.cod3_src.is_dir():
            return [f for f in RECOMP_FILES if not (self.cod3_src / f).exists()]
        with XisoImage(self.cod3_src) as img:
            return [f for f in RECOMP_FILES if not img.find(f)]

    def _cod3_size(self) -> int:
        assert self.cod3_src
        if self.cod3_src.is_dir():
            return dir_size(self.cod3_src)
        with XisoImage(self.cod3_src) as img:
            return img.total_size

    # ------------------------------------------------------------------
    # 2. Tools
    # ------------------------------------------------------------------
    def install_plan(self, recomp: bool, tc: Optional[deps.Toolchain] = None) -> List[Install]:
        """Everything this build will download or install, with where it goes,
        for the one approval at the start (owner, 2026-10-10: "things will
        require approval before downloading", "the user knows where everything
        is installed")."""
        tools_shown = self.work_real / "tools"
        tc = tc or deps.detect(self.tools_dir, self.runner)
        items = deps.plan(tc, self.tools_dir, self.o.install_deps, recomp=recomp,
                          windows_exe=self.cross_windows, rust=self._needs_rust, shown_dir=tools_shown,
                          archives=self._opens_archives)

        def want(key: str) -> None:
            if not deps._portable_ok(self.tools_dir, key):
                items.append(deps.tool_install(key, tools_shown))
        if self._needs_rust and rippers.needs_build(self.tool_root, self.runner):
            items.append(rippers.crates_install(tools_shown))
        if (self.native or self.cross_windows) and not (self.sdk_src / ".git").exists():
            items.append(self._sdk_install())
        if self.cross_windows:   # (on Windows it is this PC's own compiler, in deps.plan)
            want(deps.llvm_mingw_key())
        if self.native and IS_LINUX and self.o.appimage:
            want("appimagetool")
        if self.o.upscale_textures and not self.o.binaries_only and self._runs("upscale"):
            want(upscale.portable_key())
        if self.wsl_linux:
            items.append(deps.wsl_install(self.work_real))
        if self._ngl_vk_needs_glslang():   # [acct2-bro] 2026-11-22: the native renderer's shaders (_ngl_vk_args)
            from . import bro_windows
            items.append(bro_windows.download_install("bro-glslang-win", tools_shown))
        return items

    def _sdk_install(self) -> Install:
        fork = read_fork_file(self.patches)
        source = (f"the project's copy {fork['repo'].removesuffix('.git')} (the official "
                  "github.com/rexglue/rexglue-sdk if that can't be reached)") if fork else \
            "github.com/rexglue/rexglue-sdk (or the project's copy of it)"
        return Install("git:rexglue-sdk", f"ReXGlue SDK source at a pinned commit, from {source}, with its "
                       "submodules (git)", str(self.work_real / "rexglue-sdk"), "about 1.5 GB",
                       pinned_sources.places_of_the_sdk())

    def _sdk_parts_approval(self) -> Install:
        """The same yes as _sdk_install's (its key), for a part that has to come from a release archive."""
        return Install("git:rexglue-sdk", "ReXGlue SDK source with its submodules", str(self.sdk_src), "",
                       pinned_sources.places_of_the_sdk())

    def dependencies(self) -> None:
        # Building only in WSL needs nothing on Windows but the ripper's tools.
        recomp = self.native or self.cross_windows
        if self.o.install_deps:
            APPROVAL.require(self.install_plan(recomp), self.log)
        self.tc = deps.ensure(self.tools_dir, self.runner, self.log, self.cancel, self.o.install_deps,
                              recomp=recomp, windows_exe=self.cross_windows,
                              rust=self._needs_rust, archives=self._opens_archives)
        problems = self.tc.problems(recomp=recomp)
        if not self._needs_rust:   # no ripper to build here, so no Rust
            problems = [p for p in problems if p not in self.tc.rust_problems()]
        # [acct2-bro] 2026-11-22: the native renderer is in every Call of Duty 3 built here (recomp/CMakeLists.txt,
        # COD3_REQUIRE_NGL_VK), so on Linux its glslc is asked for now, not when CMake stops after the SDK's build
        # [setup-layout] 2026-12-01 glslang counts too: the build takes it in glslc's place (xplat_find_glslc)
        if IS_LINUX and (self.native or self.cross_windows) and self._glslc_names() and \
                not (getattr(self.tc, "glslc", None) or getattr(self.tc, "glslang", None)):
            problems.append("glslc or glslang (compiles the native renderer's shaders: the package glslc, or "
                            "glslang-tools on Ubuntu 22.04 and Mint 21, or shaderc)")
        # [missing-deps] 2026-12-23 the renderer's Vulkan headers too: CMake stopped on them only after the SDK's build
        if IS_LINUX and (self.native or self.cross_windows) and self._glslc_names() and \
                not getattr(self.tc, "vulkan_headers", None):
            problems.append(self.tc.vulkan_headers_problem())
        for note in getattr(self.tc, "optional_library_notes", lambda: [])():
            self.log.warn(note)
        if IS_WINDOWS:
            # What about this PC can make a Windows build fail (OneDrive, the
            # Store's Python, a proxy ...), in the log for anyone reading it.
            for note in pc_check.system_notes(self.work_real, self.out):
                (self.log.info if note.level == pc_check.INFO else self.log.warn)(note.text())
        if problems and self.o.skip_dep_check:
            self.log.warn("Continuing despite: " + "; ".join(problems))
        elif problems:
            how = ("Turn on 'Install missing tools' (or drop --no-install-deps) and run again, or install them "
                   "yourself." if not self.o.install_deps else
                   "Install them with your package manager and run the build again." if IS_LINUX else
                   "The log above says what went wrong with their downloads. Press Build again to retry.")
            fixes = [n.text() for n in pc_check.tool_notes(self.tc, recomp=recomp, rust=self._needs_rust)] \
                if IS_WINDOWS else []
            raise SetupError("Still missing:\n  - " + "\n  - ".join(problems) + "\n" + how +
                             ("\n\n" + "\n\n".join(fixes) if fixes else ""))
        self._ask_sdk_download_early()

    def _ask_sdk_download_early(self) -> None:
        """When an existing SDK checkout lacks the fork commit the build will
        start from (a moved pin; the first build with 2.11 in an older work
        folder), asks for that download now, with the others, instead of
        midway through the build. A "no" isn't fatal: the build then uses the
        official commit already there plus the patch files (the same SDK) and
        doesn't ask again. A new checkout is in the plan asked before."""
        if not (self.native or self.cross_windows) or not self.tc or not getattr(self.tc, "git", None):
            return
        if not (self.sdk_src / ".git").exists():
            return
        if self.native and not self.cross_windows and self._sdk_built():
            return
        source = self._sdk_source(cross_windows=IS_WINDOWS)
        if not source.fork_commit or self._sdk_has_commit(source.fork_commit):
            return
        try:
            APPROVAL.require([self._sdk_install()], self.log)
        except SetupError:
            self._sdk_download_declined = True
            self.log.info("The SDK fork's download wasn't approved: this build uses the official ReXGlue SDK already "
                          "in the work folder and the patch files, which gives the same SDK.")

    # ------------------------------------------------------------------
    # 3. Game files
    # ------------------------------------------------------------------
    def cod3_assets(self) -> None:
        assert self.cod3_src
        if self.cod3_src.is_dir() and resolved(self.cod3_src) == resolved(self.assets):
            self.log.info("Game files are already in the output folder.")
            return
        # [acct2-decomp] 2026-11-21: a file already in assets/ at the same size is kept, which is right for the same
        # disc taken out again (and keeps the censored campaign's swapped files), but not after a change of disc:
        # the discs share most paths and sizes (USA/Europe and German: 141 files of the same size with other bytes,
        # default.xex among them), so the build went on with the earlier disc's program and part of its archives.
        other = self._other_disc_in_assets()
        if other:
            self.log.info(f"The game files in {self.assets} are another disc's (default.xex {other[:12]}...): every "
                          "file is taken from this one again.")
        censor = self._censored_before(bool(other))
        if self.cod3_src.is_dir():
            self.log.info(f"Copying the extracted game files from {self.cod3_src}")
        else:
            self.log.info(f"Extracting {self.cod3_src.name} (read-only) into {self.assets}")
        disc_programs.take_files(self.cod3_src, self.assets, self.log, self.cancel, "assets", again=bool(other))
        if other:
            self._drop_other_disc_files(other)
        if censor is not None:
            from . import censored
            censored.after_rebuild(self.assets, censor, self.log, self.cancel)

    def _censored_before(self, overwrite: bool):
        """[acct2-decomp] 2026-11-21: the censored campaign's files that the copy will write over go into
        assets/censored/ first (c3w/censored.py before_rebuild); what after_rebuild needs, or None."""
        from . import censored
        try:
            return censored.before_rebuild(self.assets, self._cod3_xex_sha1(), overwrite, self.log, self.cancel)
        except (SetupError, OSError) as e:
            self.log.warn(f"The censored campaign's files couldn't be put aside before the copy: {e}")
            return None

    def _other_disc_in_assets(self) -> str:
        """[acct2-decomp] 2026-11-21: the SHA-1 of <output>/assets/default.xex when it isn't this build's source's
        (the game files there are another disc's), else ""."""
        old = self.assets / "default.xex"
        if not old.is_file() or old.is_symlink():
            return ""
        try:
            have = sha1_file(old)
        except OSError:
            return ""
        return have if have != self._cod3_xex_sha1() else ""

    def _drop_other_disc_files(self, other_sha1: str) -> None:
        """[acct2-decomp] 2026-11-21: after the files were taken from another disc, the files only the earlier disc
        has (by the discs' lists, c3w/disc_files.py) go from assets/ when they still hold exactly that disc's bytes,
        so this disc's game and the rips don't read them. One that differs (changed here) is kept and named in the
        log; with a disc that has no list (an unknown one), nothing goes. The earlier disc's voice files stay: they
        are the alternate voices (c3w/voices.py), which the Voices setting can still choose."""
        from . import disc_files
        old_disc = disc_files.disc_by_xex(other_sha1)
        new_disc = disc_files.disc_by_xex(self._cod3_xex_sha1())
        if not old_disc or not new_disc:
            return
        try:
            new_files = disc_files.known_files(new_disc)
            old_files = disc_files.known_files(old_disc)
        except SetupError as e:
            self.log.warn(f"The earlier disc's own files stay in {self.assets}: {e}")
            return
        from . import voices
        removed, kept, voice_files = 0, [], 0
        for low, known in sorted(old_files.items()):
            if low in new_files:
                continue
            if voices.is_voice_file(known.path):
                # The earlier disc's voices: the alternate voices (c3w/voices.py) never share a name with this
                # disc's, and the Voices setting can still pick them.
                voice_files += 1
                continue
            path = self.assets / known.path
            if path.is_symlink() or not path.is_file() or not is_within(path, self.assets):
                continue
            try:
                if path.stat().st_size == known.size and _md5_file(path) == known.md5:
                    path.unlink()
                    removed += 1
                    continue
            except OSError:
                pass   # unreadable, or in use (Windows): kept, and said below
            kept.append(known.path)
        if removed:
            self.log.info(f"Removed {removed} file(s) only {old_disc.name} has from {self.assets}.")
        if voice_files:
            self.log.info(f"{old_disc.name}'s voices stay ({voice_files} file(s)): Voices can still choose them.")
        if kept:
            self.log.warn(f"{len(kept)} file(s) only {old_disc.name} has stay in {self.assets} (changed here, or "
                          "in use): " + ", ".join(kept[:5]) + (", ..." if len(kept) > 5 else ""))

    # ------------------------------------------------------------------
    # 4. The ripper and the rips
    # ------------------------------------------------------------------
    @property
    def _opens_archives(self) -> bool:
        """[portable-1221] 2026-12-22 This build takes files out of World at War's PC disc or of map pack downloads,
        which 7-Zip and innoextract open. No other build needs these two, so it doesn't download them."""
        return self.waw.kind == waw.PC_DISC or bool(self.map_packs)

    @property
    def _needs_rust(self) -> bool:
        """Rust is needed to build the ripper: in every full build (unless
        only the game is made), not in a repair that doesn't rip or can use
        the ripper already in the output folder."""
        if IS_WINDOWS and self._prebuilt_rip_works():
            return False   # a release download's engine/bin/win-amd64/rip.exe: no Rust needed at all
        return not self.o.binaries_only and self._runs("ripper") and not self._reusable_rip()

    def _prebuilt_rip_works(self) -> bool:
        """The prebuilt ripper a release download ships runs and writes the
        current output layout (checked once)."""
        if self._prebuilt_ok is None:
            self._prebuilt_ok = not rippers.needs_build(self.tool_root, self.runner)
        return self._prebuilt_ok

    def _reusable_rip(self) -> Optional[Path]:
        """In a repair: the ripper an earlier build copied into <output>/tools,
        if it still runs and writes the current output layout (so it isn't
        built again). None in a normal build."""
        if not self.repairing:
            return None
        if self._reusable is None:
            rip = self.out / "tools" / exe_name("rip")
            self._reusable = (rip if rip.is_file() and rippers.works(rip, self.runner) else False,)
        return self._reusable[0] or None

    def ripper(self) -> None:
        reuse = self._reusable_rip()
        if reuse:
            self.log.info(f"Using the ripper in the output folder: {reuse}")
            self.rip = reuse
            return
        assert self.tc
        rip = rippers.get_rip(self.tool_root, self.work / "rust-target", self.tools_dir, self.tc.cargo,
                              self.o.jobs, self.runner, self.log, env=self.tc.env)
        self.rip = rippers.install_copy(rip, self.out)
        if self.cross_windows:
            # Optional: a failure here is reported but doesn't stop the build.
            try:
                exe = rippers.build_windows_rip(self.tool_root, self.work / "rust-target", self.tools_dir,
                                                self.tc.cargo, self.tc.mingw, self.o.jobs, self.runner, self.log,
                                                env=self.tc.env)
                self.log.info(f"Windows ripper: {rippers.install_copy(exe, self.out)}")
            except SetupError as e:
                self.log.warn(f"The Windows ripper wasn't made: {e}")

    def rip_cod3(self) -> None:
        assert self.rip
        target = self.out / COD3_DATA
        self.log.info(f"Ripping textures, meshes and materials into {target}...")
        rippers.rip_cod3(self.rip, self.assets / "sp", target, self.o.jobs, self.runner, self.log)
        # [claude-9b-think] 2026-10-27 UNTESTED (Part D): cod3mp's own button pictures (its mp/global.cod holds the
        # atlas under the same name with another picture), for the HD pack too (c3w/atlas_cells.py add_mp_atlases).
        # Optional: a failure leaves cod3mp's buttons as the game has them.
        scratch = self.work / "mp_atlases"
        try:
            added = atlas_cells.add_mp_atlases(
                self.rip, self.assets / "mp" / "global.cod", target / "textures", scratch,
                lambda cmd: self.runner.run(cmd, quiet=True),
                lambda path: safe_rmtree(path, self.work, self.protected, self.log))
            if added:
                self.log.info(f"Added the multiplayer program's {added} button picture atlas(es) to the textures "
                              "for the HD pack.")
        except (SetupError, OSError) as e:
            self.log.warn(f"The multiplayer program's button pictures weren't added for the HD pack: {e}")
        # A pack from an earlier build may give textures the wrong picture;
        # repaired here so it's safe even if this build doesn't pack again.
        upscale.repair_old_pack(target / upscale.PACK_NAME, self.log)

    def upscale_textures(self) -> None:
        """Optional, so a failure is reported and the build goes on; only
        Cancel stops it."""
        textures = self.out / COD3_DATA / "textures"
        if not textures.is_dir():
            self.log.warn(f"No ripped textures in {textures}; nothing to upscale.")
            return
        settings = upscale.Settings(self.o.upscale_model, self.o.upscale_noise, self.o.upscale_scale)
        try:
            # [setup-layout] 2026-11-24 a rip that can't be upscaled is said before anything is deleted: "Upscale
            # every texture again" deleted the copies first and then stopped on an old rip, leaving none.
            if self.o.upscale_from_scratch and upscale.wanted_pictures(textures) is None:
                raise SetupError(f"{textures / upscale.KEYS_FILE} is missing or from an older ripper, so the copies "
                                 "from before were kept; build again to rip the game with the current ripper")
            if self.o.upscale_from_scratch:   # [acct2-main] every copy made again
                freed, left = upscale.delete_generated(self.out, frozenset({upscale.PICTURES}), self.log)
                if left:
                    raise SetupError(f"the copies from before couldn't all be deleted ({left[0]})")
                self.log.info(f"Deleted the upscaled copies from before ({human(freed)}); every texture is "
                              "upscaled again.")
            out = upscale.output_dir(textures.parent, self.log)
            tool = deps.fetch_portable(upscale.portable_key(), self.tools_dir, self.runner, self.log, self.cancel)
            done, missing = upscale.upscale_folder(tool, textures, out, self.work / "upscale", settings,
                                                   self.runner, self.log, self.cancel)
        except (SetupError, OSError) as e:
            self.log.warn(f"The textures weren't upscaled: {e}\nwaifu2x needs a graphics card with a Vulkan "
                          "driver. The game and the original textures are not affected.")
            return
        if missing:
            self.log.warn(f"{missing} textures couldn't be upscaled (waifu2x's messages are above); the "
                          "originals are used for those.")
        self.log.info(f"Upscaled {done} textures into {out}.")

    def hd_texture_pack(self) -> None:
        """The upscaled copies packed for the playable game: data/cod3/
        hd_textures, the same compressed formats as the game's own textures
        at the copies' size, whatever the scale (`rip cod3-hd-pack`;
        c3w/upscale.py). Optional like
        the upscaling: a failure is reported, the build goes on and the game
        uses its own textures. Runs even when this build's upscaling failed,
        so copies from an earlier build still get packed."""
        assert self.rip
        textures = self.out / COD3_DATA / "textures"
        upscaled = upscale.output_dir(textures.parent, self.log)
        pack = textures.parent / upscale.PACK_NAME
        if not upscaled.is_dir() or not any(upscaled.glob("*.png")):
            self.log.warn(f"No upscaled textures in {upscaled}, so there is no HD texture pack for the game; "
                          "it uses its own textures.")
            return
        if not (textures / upscale.KEYS_FILE).is_file():
            # Only a ripper older than output layout 2 leaves it out.
            self.log.warn(f"The rip in {textures} has no {upscale.KEYS_FILE}, which says which game texture "
                          "each file is, so the HD textures can't be packed for the game. Build again to rip "
                          "with the current ripper.")
            return
        self.log.info(f"Packing the upscaled textures for the game into {pack} (at their upscaled size, in the "
                      "same compressed formats as the game's own)...")
        try:
            rc = rippers.hd_pack(self.rip, textures, upscaled, pack, self.o.jobs, self.runner, self.log)
            failure = f"the ripper stopped with exit code {rc} (its messages are above)" if rc != 0 else ""
        except (SetupError, OSError) as e:
            failure = str(e)
        if not failure and not upscale.pack_ready(pack):
            failure = f"the ripper finished without writing {upscale.PACK_INDEX}"
        if failure:
            earlier = (f" The pack from an earlier build in {pack} stays in use." if upscale.pack_ready(pack)
                       else " The game uses its own textures.")
            self.log.warn(f"The HD texture pack wasn't made: {failure}.{earlier}")
            return
        self.log.info(f"HD texture pack ready: {upscale.pack_size(pack)} textures in {pack}. The game uses them "
                      "while F2 > Video > \"HD textures (waifu2x)\" is on (the default).")

    def user_texture_pack(self) -> None:
        """The player's own pictures (data/cod3/user_textures_png, for example
        for the insignia in lists/insignia_textures.txt) packed for the game
        into data/cod3/user_textures (c3w/user_textures.py, `rip
        cod3-user-pack`). Local work, nothing downloaded. Optional: a failure
        is reported and the build goes on; the game then uses the pack from an
        earlier build, if any, or its own textures."""
        assert self.rip
        data = self.out / COD3_DATA
        folder = user_textures.prepare_folder(data, self.tool_root)
        # [acct2-main] 2026-11-28 (owner 12:00 "check for flaws with building and censoring"): also when the insignia
        # censor is chosen and its pictures aren't made yet (pack_out_of_date): they are made by this build, so
        # before, a censor ticked before the first pack build was left out of every full build.
        if not user_textures.user_pictures(data) and not user_textures.pack_keys(data) and \
                not user_textures.pack_out_of_date(data):
            self.log.info(f"No pictures of your own in {folder} (optional: to replace the insignia or other "
                          "textures, see docs/TEXTURE_REPLACEMENT.md).")
            return
        try:
            user_textures.build(self.rip, data, self.tool_root, self.o.jobs, self.runner, self.log)
        except (SetupError, OSError) as e:
            self.log.warn(f"The user texture pack wasn't made: {e}")

    def rip_waw(self) -> None:
        assert self.rip and self.tc
        if self.waw.kind == waw.NONE or not self.waw.path:
            # Left out (or not found): an earlier World at War rip in the output
            # stays as it is. (Before 2026-10-10 it was removed here first.)
            self.log.info("World at War isn't used this time; skipping. "
                          "An earlier World at War rip in the output folder is kept.")
            return
        data = self.out / waw.OUTPUT_DATA
        # The new source is unpacked and checked first; only then does the new
        # rip replace the last one (which may come from another source), so a
        # source that fails or a Cancel leaves the earlier rip in place.
        # Added custom maps always stay.
        folder = waw.prepare(self.waw, self.work, self.tc.sevenzip, self.tc.unshield, self.runner, self.log,
                             self.cancel)
        if not folder:
            self.log.info("No World at War source chosen; skipping.")
            return
        files = waw.fastfiles(folder)
        if not files:
            raise SetupError(f"No fastfiles (zone/*.ff) found in {folder}.")
        self.runner.check_cancel()
        if data.is_dir():
            for old in data.iterdir():
                if old.is_dir() and old.name != waw.CUSTOM_MAPS.name:
                    safe_rmtree(old, data, [p for p in self.protected if p != self.out], self.log)
        files += self._map_pack_fastfiles(files)
        # [fastfiles] Other games' fastfiles in the folder are named and left out.
        files = rippers.world_at_war_only(files, self.log)
        if not files:
            raise SetupError(f"None of the fastfiles in {folder} are World at War's (see above).")
        self.log.info(f"Ripping {len(files)} World at War fastfiles from the {waw.KIND_LABELS[self.waw.kind]}"
                      f"{' and map packs' if self.map_packs and self.waw.kind != waw.STEAM else ''}...")
        ok, errors = rippers.rip_fastfiles(self.rip, files, data, self.runner, self.log)
        self.waw_ripped = ok
        if not ok:   # World at War is optional: say so, but build Call of Duty 3 anyway
            self.log.warn(f"None of the {len(files)} World at War fastfiles could be ripped; continuing "
                          "without World at War.")
        for e in errors[:20]:
            self.log.warn(e)
        if errors:
            self.log.warn(f"{len(errors)} of {len(files)} fastfiles couldn't be ripped (listed above).")

    def _map_pack_fastfiles(self, source_files: List[Path]) -> List[Path]:
        """The map pack fastfiles the source lacks, taken out of the patch
        downloads into data/waw/map_packs/ (kept: their .iwd files hold the
        maps' textures and sounds)."""
        if not self.map_packs:
            return []
        if self.waw.kind == waw.STEAM:
            self.log.info("The Steam version already has every map pack, so the map pack downloads aren't used.")
            return []
        assert self.tc
        unpackers = map_packs.Unpackers(self.tc.sevenzip, self.tc.unshield, self.tc.innoextract)
        dest = self.out / map_packs.OUTPUT
        extra: List[Path] = []
        for patch in self.map_packs:
            self.log.info(f"Taking the map packs out of {patch.name} (its installer is not run)...")
            extra += map_packs.extract(patch, dest, self.work, unpackers, self.runner, self.log, self.cancel)
        new, already = map_packs.missing_from(source_files, sorted(set(extra)))
        if already:
            self.log.info(f"Already in the {waw.KIND_LABELS[self.waw.kind]}, so not taken from the patches: "
                          + ", ".join(already))
        self.log.info(f"Map pack fastfiles added: {', '.join(p.stem for p in new) or 'none'}")
        return new

    # ------------------------------------------------------------------
    # 4. SDK
    # ------------------------------------------------------------------
    @property
    def sdk_src(self) -> Path:
        return self.work / "rexglue-sdk"

    @property
    def own_sdk(self) -> SdkBuild:
        """The SDK's build whose programs run on this system: its rexglue translates the games' code."""
        return sdk_builds.for_system(IS_WINDOWS)

    @property
    def sdk_install(self) -> Path:
        return self.own_sdk.install_folder(self.sdk_src)

    @property
    def rexglue(self) -> Path:
        return self.sdk_install / "bin" / exe_name("rexglue")

    def _git(self, *args: str, cwd: Optional[Path] = None, check: bool = True) -> int:
        assert self.tc and self.tc.git
        return self.runner.run([self.tc.git, *self._git_config(), *args], cwd=cwd or self.sdk_src,
                               env=self.tc.env, check=check)

    def _clean_checkout(self, commit: Optional[str] = None) -> None:
        """The pinned commit (the official one unless another is given) with
        nothing else on it, so exactly the current patches go in: an edited or
        removed patch, or the Windows-only ones a cross build added, don't
        carry over. Build and install folders (out/) and the submodules are
        kept; the submodules' files go back to what they hold at their commit."""
        self._git("checkout", "-q", "--force", commit or SDK_COMMIT)
        self._git("clean", "-fdq", "-e", "out/")
        # [rexglue-native] 2026-11-16 and every submodule back to its own files: patch 0316 is the first into one
        # (thirdparty/sdl3), and the checkout above leaves submodules as they were, so a second build in a kept
        # work folder (Linux, then Windows) found 0316 half applied and stopped. git runs the command with its own
        # sh on every host (Git for Windows too), so it is one argument, not a shell line of ours.
        # `reset --hard` also mends a submodule whose first checkout was cut off (nothing in its index yet). One that
        # can't be put back holds unknown files, so it is never built from: all of them are downloaded again.
        if self._git("submodule", "foreach", "--recursive", "--quiet",
                     "git reset -q --hard && git clean -fdq", check=False) != 0:
            self.log.warn("Couldn't put the SDK's submodules back to their own files; downloading them again.")
            self._start_submodules_over()

    FORK_REMOTE = "cod3-fork"

    def _sdk_source(self, cross_windows: bool = False) -> SdkSource:
        return plan_sdk_source(self.patches, cross_windows, sdk_shaders.version())

    def _sdk_has_commit(self, commit: str) -> bool:
        """Whether the SDK checkout already has that commit (asked quietly:
        git's "not a valid object" isn't news for the log)."""
        assert self.tc
        if not (self.sdk_src / ".git").exists():
            return False
        rc, _ = self.runner.capture([self.tc.git, *self._git_config(), "cat-file", "-e", f"{commit}^{{commit}}"],
                                    cwd=self.sdk_src, env=self.tc.env)
        return rc == 0

    def _fetch_fork(self, source: SdkSource) -> bool:
        """Fetches the fork's pinned commit into the SDK checkout; False when
        it can't be had (no network, the fork gone or private)."""
        assert source.fork_repo and source.fork_commit and self.tc
        # [acct2-decomp] Asked quietly: a fresh checkout has no such remote yet ("error: No such remote" read as a
        # failure in the log).
        rc, _ = self.runner.capture([self.tc.git, *self._git_config(), "remote", "get-url", self.FORK_REMOTE],
                                    cwd=self.sdk_src, env=self.tc.env)
        if rc == 0:
            self._git("remote", "set-url", self.FORK_REMOTE, source.fork_repo)
        else:
            self._git("remote", "add", self.FORK_REMOTE, source.fork_repo)
        for repository in (self.FORK_REMOTE, SDK_REPO):   # GitHub serves a fork's commits from the other one too
            if self._git("fetch", "--depth", "1", repository, source.fork_commit, check=False) == 0:
                break
        return self._sdk_has_commit(source.fork_commit)

    def _source_fetcher(self) -> pinned_sources.SourceFetcher:
        """Fetches pinned sources from the first of their places that has them."""
        assert self.tc
        return pinned_sources.SourceFetcher(self.tools_dir, self.tc.git, self.runner, self.log, self.tc.env,
                                            self._git_config(), approval=self._sdk_parts_approval())

    def _checkout_sdk(self, source: SdkSource) -> str:
        """Puts the SDK source in sdk_src and returns the commit it started
        from: the fork's pinned commit plus the patch files it doesn't hold
        yet, or, when the fork can't be used or fetched, the official commit
        plus every patch file (the same tree either way)."""
        assert self.tc
        if not (self.sdk_src / ".git").exists():
            self.sdk_src.mkdir(parents=True, exist_ok=True)
            self._git("init", "-q")
            self._git("remote", "add", "origin", SDK_REPO)
        with git_folder.InUse(self.sdk_src / ".git"):
            git_folder.remove_locks_left_behind(self.sdk_src / ".git", self.log)
            return self._checkout_sdk_source(source)

    def _checkout_sdk_source(self, source: SdkSource) -> str:
        """_checkout_sdk's work, once the folder is this tool's alone."""
        assert self.tc
        if source.fork_commit:
            use_fork = self._sdk_has_commit(source.fork_commit)
            if not use_fork:
                try:
                    if getattr(self, "_sdk_download_declined", False):
                        raise SetupError("declined at the start of the build")
                    APPROVAL.require([self._sdk_install()], self.log)
                except SetupError:
                    if not self._sdk_has_commit(SDK_COMMIT):
                        raise
                    self.log.warn("The SDK download wasn't approved; using the official ReXGlue SDK already in the "
                                  "work folder and the patch files instead, which gives the same SDK.")
                else:
                    self.log.info(f"Downloading the ReXGlue SDK source (the project's fork) into "
                                  f"{self.work_real / 'rexglue-sdk'}...")
                    use_fork = self._fetch_fork(source)
                    if not use_fork:
                        self.log.warn(f"Couldn't fetch the project's SDK fork ({source.fork_repo}); using the "
                                      "official ReXGlue SDK and the patch files instead, which gives the same SDK.")
            if use_fork:
                newer = f", plus {len(source.fork_patches)} newer patch file(s)" if source.fork_patches else ""
                self.log.info(f"SDK source: the project's fork {source.fork_repo} at {source.fork_commit[:9]}{newer}")
                self._clean_checkout(source.fork_commit)
                self._fetch_submodules()
                self._apply_submodule_parts(source.fork_submodule_patches)
                self._apply_patches(source.fork_patches)
                return source.fork_commit
        else:
            self.log.info(f"SDK source: the official ReXGlue SDK and the patch files ({source.why_not_fork}).")
        if not self._sdk_has_commit(SDK_COMMIT):
            APPROVAL.require([self._sdk_install()], self.log)
            self.log.info(f"Downloading the ReXGlue SDK source into {self.work_real / 'rexglue-sdk'}...")
            self._source_fetcher().fetch(pinned_sources.SDK, self.sdk_src)
        self._clean_checkout(SDK_COMMIT)
        self._fetch_submodules()
        self._apply_patches(source.official_patches)
        return SDK_COMMIT

    def _apply_submodule_parts(self, patches: List[Path]) -> None:
        """What patch files the fork holds change inside submodules: git keeps those files in repositories of their own,
        so the fork's commits can't have that part."""
        for p in patches:
            only = [f"--include={name}" for name in files_in_submodules(p)]
            self.log.info(f"Applying {p.name} to the SDK's submodules")
            if self._git("apply", *only, str(lf_patch(p, self.work / "patches-lf")), check=False) != 0:
                raise SetupError(f"Patch {p.name} doesn't apply to the SDK's submodules. Delete {self.sdk_src} "
                                 "and run again.")

    def _apply_patches(self, patches: List[Path]) -> None:
        for p in patches:
            p = lf_patch(p, self.work / "patches-lf")
            if self._git("apply", "--check", str(p), check=False) == 0:
                self.log.info(f"Applying {p.name}")
                self._git("apply", str(p))
            elif self._git("apply", "--reverse", "--check", str(p), check=False) == 0:
                self.log.info(f"{p.name} already applied")
            else:
                raise SetupError(f"Patch {p.name} doesn't apply to the SDK checkout. Delete {self.sdk_src} "
                                 "and run again.")
        # The precompiled Vulkan resolve shaders, for the 4096-tile EDRAM of
        # patch 0010 (edited word by word; see c3w/sdk_shaders.py).
        try:
            n = sdk_shaders.edit_sdk(self.sdk_src)
        except sdk_shaders.ShaderEditError as e:
            raise SetupError(f"Couldn't adapt the SDK's resolve shaders to the larger EDRAM: {e}") from None
        if n:
            self.log.info(f"Adapted {n} Vulkan resolve shaders to the 4096-tile EDRAM")

    # What git prints about a submodule it couldn't set up; the quoted part is
    # the submodule's path (relative, or absolute for "clone of ... into").
    _SUBMODULE_ERROR = re.compile(r"(?:submodule(?: path)?|[Ff]ailed to clone) '([^']+)'")

    def _fetch_submodules(self) -> None:
        """git submodule update, with repair. A clone that was cut off (network
        drop, antivirus, Windows' path length limit, the tool closed midway)
        leaves a broken copy in .git/modules, and from then on git only says
        "could not get a repository handle for submodule". Such copies are
        removed (they hold nothing but downloaded SDK sources, inside the work
        folder) and the download is tried again: shallow, shallow after the
        repair, then with full history. From the second try on, a submodule
        that failed is fetched from the next of its places (pinned_sources.
        SubmoduleAddresses), and the tries go on while there is one.

        Submodules inside submodules are left out: the only one there is
        (munit, in simde) belongs to simde's own tests, which nothing here
        builds."""
        self.log.info("Downloading SDK dependencies (git submodules)...")
        self._git("submodule", "sync", check=False)
        addresses = pinned_sources.SubmoduleAddresses(self._source_fetcher(), self.sdk_src)
        addresses.use_own_downloads()
        attempts = [("--depth", "1"), ("--depth", "1"), ()]
        n = 0
        while n < len(attempts):
            depth = attempts[n]
            failed: List[str] = []

            def watch(line: str) -> None:
                failed.extend(self._SUBMODULE_ERROR.findall(line))

            # (protocol.file: git refuses submodules from a folder unless told; a zip from the input folder becomes one)
            rc = self.runner.run([self.tc.git, *self._git_config(), "-c", "protocol.file.allow=always", "submodule",
                                  "update", "--init", "--jobs", "4", *depth],
                                 cwd=self.sdk_src, env=self.tc.env, check=False, line_filter=watch)
            if rc == 0:
                return
            repaired = self._repair_submodules(failed)
            if n > 0 and addresses.use_next(repaired):
                continue   # the same way once more, from other places
            if n == len(attempts) - 1:
                raise SetupError("The SDK's submodules couldn't be downloaded"
                                 + (f" ({', '.join(repaired)})" if repaired else "")
                                 + ". The log says why; check the internet connection and build again.")
            if n == 0:
                self.log.warn("Submodule download failed" + (f" ({', '.join(repaired)} repaired)" if repaired
                                                             else "") + "; trying again.")
            else:
                if not repaired:
                    # Nothing named in the errors: start every submodule over.
                    self._start_submodules_over()
                self.log.warn("Submodule download failed again; retrying with full history.")
            n += 1

    def _start_submodules_over(self) -> None:
        """Removes every submodule's files and git's own copies of them; _fetch_submodules downloads them again."""
        self._git("submodule", "deinit", "--all", "--force", check=False)
        safe_rmtree(self.sdk_src / ".git" / "modules", self.sdk_src, self.protected, self.log)

    def _repair_submodules(self, paths: List[str]) -> List[str]:
        """Removes the broken copies of the named submodules (git's own clone in
        .git/modules and the checkout). Returns the paths it repaired."""
        repaired = []
        root = self.sdk_src.resolve()
        for raw in dict.fromkeys(paths):
            p = Path(raw)
            p = (p if p.is_absolute() else root / p).resolve()
            if p == root or not is_within(p, root):
                continue
            rel = p.relative_to(root)
            for target in (root / ".git" / "modules" / rel, p):
                safe_rmtree(target, root, self.protected, self.log)
            repaired.append(rel.as_posix())
        return repaired

    def _git_config(self) -> List[str]:
        return ["-c", "core.longpaths=true"] if IS_WINDOWS else []

    def _sdk_stamp_data(self, build: SdkBuild) -> dict:
        """What that build of the SDK depends on; it is made again when any of it changes (its stamp file)."""
        windows = build is sdk_builds.FOR_WINDOWS
        # [acct2-decomp] "tracy" only when on: an SDK built before the box (Tracy on, harmless) still counts as built.
        data = {**self._sdk_source(cross_windows=windows).key, "shaders": sdk_shaders.version(),
                **({"tracy": True} if self.o.tracy else {})}
        if windows:
            return {**data, "toolchain": deps.PORTABLE[deps.llvm_mingw_key()].file.sha256, "backends": "d3d12+vulkan"}
        # "fidelityfx": always False now; kept so an SDK built before still counts as built.
        # [missing-deps] 2026-12-23 "libraries": CMake leaves features out when one is missing, so the SDK is made
        # again when what the PC has changes.
        return {**data, "compiler": str(self.tc.cxx if self.tc else None), "fidelityfx": False, "backends": "vulkan",
                "libraries": self.tc.libraries_present() if self.tc else []}

    def _sdk_built(self) -> bool:
        """This system's own SDK is there, built from what the project has now."""
        return self.own_sdk.is_current(self.sdk_src, self.work, self._sdk_stamp_data(self.own_sdk))

    def sdk(self) -> None:
        """This system's SDK. On Windows that is the one the Linux setup tool makes the Windows versions with: the
        same compiler, sources and patches."""
        if IS_WINDOWS:
            self._windows_sdk()
        elif self._sdk_built():
            self.log.info("ReXGlue SDK already built.")
        else:
            self._make_sdk(sdk_builds.FOR_LINUX, "SDK", self._configure_linux_sdk)

    def _make_sdk(self, build: SdkBuild, label: str, configure: Callable[[Path], None]) -> None:
        """Makes one build of the SDK: the pinned commit (the project's fork, or the official SDK), its submodules
        and the patch files that go on top, then configure(its build folder) and the compile."""
        assert self.tc
        build_dir = build.build_folder(self.sdk_src)
        stamp_data = self._sdk_stamp_data(build)
        # [waw-decomp] 2026-11-16 Files whose bytes are what this SDK was last built with keep that build's dates
        # (c3w/sdk_dates.py), so only what really changed is compiled again. Each build keeps its own record, so
        # switching between the Linux and the Windows SDK doesn't re-date what the other one built from.
        dates = self._sdk_dates(build.name, build_dir)
        self._checkout_sdk(self._sdk_source(cross_windows=build is sdk_builds.FOR_WINDOWS))
        self._settle_sdk_dates(dates)
        configure(build_dir)
        self.log.info(f"Building the {label} with {self.o.jobs} threads (this takes a while)...")
        self._compile_sdk(build_dir, label)
        write_json(build.stamp(self.work), stamp_data)
        dates.remember()   # [waw-decomp] 2026-11-16 the files as this build saw them

    def _compile_sdk(self, build_dir: Path, label: str) -> None:
        """Compiles the configured SDK into its install folder. When that finds a file gone which the build had just
        made, the error says what takes such files."""
        assert self.tc
        vanished: List[str] = []   # [acct2-decomp] files the build made that were gone when it installed them
        try:
            self.runner.run([self.tc.cmake, "--build", build_dir, "--config", "Release", "--target", "install",
                             "--parallel", str(self.o.jobs)],
                            cwd=self.sdk_src, env=self.tc.env, quiet=True,
                            line_filter=self._note_vanished(self._ninja_progress(label), vanished))
        except SetupError:
            if vanished:
                raise SetupError(self._vanished_message(vanished)) from None
            raise

    def _vanished_message(self, vanished: List[str]) -> str:
        """[acct2-decomp] 2026-11-05 (a user's Windows build: "file INSTALL cannot find ...TracyClient.dll", the DLL
        linked two minutes before): what to do when files the build had just made are gone."""
        names = ", ".join(dict.fromkeys(Path(v.replace("\\", "/")).name for v in vanished))
        where = str(self.work_real)
        if str(self.work) != where:
            where += f" (reached as {self.work})"
        if IS_WINDOWS:
            # [acct2-decomp] 2026-11-05 10:16 (owner: the user's antivirus was Kaspersky): not only Windows Security.
            return (f"The build made {names}, and it was gone when the build went to copy it: an antivirus "
                    "almost always does that to a newly built program file. Restore it from your antivirus's "
                    "quarantine, or add the work folder to its exclusions: "
                    f"{where}. Windows Security: Virus & threat protection > Protection history (restore), or "
                    "Virus & threat protection settings > Exclusions. Kaspersky, Norton, Avast, Bitdefender, ESET "
                    "and the others: their Quarantine (or Reports) and their Exclusions (or Exceptions) in the "
                    "settings. Then press Build again: the build goes on from where it stopped.")
        return (f"The build made {names}, and it was gone when the build went to copy it. Something removed it "
                f"from the work folder {where} (an antivirus, a cleanup tool, a full disk?); press Build again.")

    def _sdk_dates(self, flavor: str, build_dir: Path) -> sdk_dates.SdkDates:
        """[waw-decomp] 2026-11-16 The dates of one SDK flavor's source files around its checkout: every patch
        file of both lists (so each flavor's record also holds what only the other one patches) and the resolve
        shader headers sdk_shaders edits."""
        return sdk_dates.SdkDates(self.sdk_src, self.work, flavor, build_dir, patch_files(self.patches, True),
                                  more=lambda: sdk_shaders.resolve_shader_headers(self.sdk_src))

    def _settle_sdk_dates(self, dates: sdk_dates.SdkDates) -> None:
        """[waw-decomp] 2026-11-16 After a checkout: recorded dates back on the files with the recorded bytes."""
        kept, renewed = dates.settle()
        self.log.info(f"SDK source ({dates.flavor}): {kept} patched file(s) kept the date of the last build (same "
                      f"bytes), {renewed} dated now.")

    def _failure_hint(self, lines: List[str]) -> str:
        """[acct2-bro] 2026-11-22 The PC's known troubles first (pc_check), then a compile or link error of the
        code itself (c3w/build_failure.py)."""
        return pc_check.failure_hint(lines) or build_failure.ours_hint(lines, TOOL_VERSION)

    def _start_over_if_stale(self, build_dir: Path, text: Optional[str] = None, **configure) -> bool:
        """[acct2-bro] 2026-11-22 Start build_dir over when its CMakeCache.txt was made for another configure than
        the one about to run (c3w/build_folder.stale_reasons: configure names its source, compilers, make program,
        generator, SDK prefix, toolchain file). True when it was removed."""
        if text is None:
            try:
                text = (build_dir / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
            except OSError:
                return False
        configure.setdefault("make_program", self.tc.ninja if self.tc else None)
        why = build_folder.stale_reasons(text, windows=IS_WINDOWS, **configure)
        if not why:
            return False
        self.log.info(f"{build_dir.name}: {'; '.join(why)}; starting that build folder over.")
        safe_rmtree(build_dir, self.work, self.protected, self.log)
        return True

    def _forget_other_compiler(self, build_dir: Path, source: Optional[Path] = None,
                               generator: Optional[str] = None, sdk_prefix: Optional[Path] = None) -> None:
        """A build folder configured with another compiler (say clang 18
        before the switch to 20) can't be reused: CMake refuses to change
        compilers in place. Start that folder over.
        [acct2-bro] 2026-11-22: judged as CMake judges it (c3w/build_folder.py): the source folder, both compilers
        and the make program as written (not through links: 2.47.0's renamed work folder link left the game's
        build folder configured through the old name; CMake then threw its cache away in the middle of the
        configure and lost the -D settings), the generator, and for the game the SDK the cache names."""
        assert self.tc
        cache = build_dir / "CMakeCache.txt"
        try:
            text = cache.read_text(encoding="utf-8", errors="replace")
        except OSError:
            return
        if self._start_over_if_stale(   # [acct2-bro] 2026-11-22
                build_dir, text, source=source, generator=generator, sdk_prefix=sdk_prefix,
                compilers={"CMAKE_C_COMPILER": self.tc.cc, "CMAKE_CXX_COMPILER": self.tc.cxx}):
            return
        # [waw-decomp] 2026-11-16 (rc2-paths): also one configured from another source folder name: the SDK's, made
        # through the work folder's real name before -S named the link (a configure that failed on a ";" there
        # leaves a build folder that can't be reused: "requires changing an RPATH ... unless on an ELF-based ...").
        home = re.search(r"^CMAKE_HOME_DIRECTORY:\w+=(.*)$", text, re.MULTILINE)
        if source is not None and home and \
                os.path.normcase(home.group(1).strip()) != os.path.normcase(Path(source).as_posix()):
            self.log.info(f"{build_dir.name}: configured from {home.group(1).strip()}, now from {source}; "
                          "starting that build folder over.")
            safe_rmtree(build_dir, self.work, self.protected, self.log)
            return
        m = re.search(r"^CMAKE_CXX_COMPILER:\w+=(.*)$", text, re.MULTILINE)
        if m and resolved(Path(m.group(1).strip())) != resolved(Path(str(self.tc.cxx))):
            self.log.info(f"{build_dir.name}: configured with {m.group(1).strip()}, now using {self.tc.cxx}; "
                          "starting that build folder over.")
            safe_rmtree(build_dir, self.work, self.protected, self.log)

    def _configure_linux_sdk(self, build_dir: Path) -> None:
        assert self.tc
        self._forget_other_compiler(build_dir, self.sdk_src)   # [waw-decomp] 2026-11-16 (rc2-paths): the source too
        self.log.info("Configuring the SDK...")
        # [waw-decomp] 2026-11-16 (rc2-paths): the source folder named with -S. Without it CMake takes the folder from
        # getcwd(), which resolves the work folder's plain link (common.build_path) back to its real name, so a
        # character CMake can't take there (";", "[ab]") broke the SDK's configure even through the link.
        # [missing-deps] 2026-12-23 --fresh: CMake keeps a header it didn't find as not found (libudev's), so an SDK
        # that is made again looks at the PC again. What was compiled stays.
        self.runner.run([self.tc.cmake, "--fresh", "-S", self.sdk_src, "--preset", sdk_builds.FOR_LINUX.name,
                         f"-DCMAKE_C_COMPILER={self.tc.cc}", f"-DCMAKE_CXX_COMPILER={self.tc.cxx}",
                         f"-DCMAKE_MAKE_PROGRAM={self.tc.ninja}", self._python_setting(),
                         "-DREXGLUE_BUILD_TESTS=OFF", "-DBUILD_TESTING=OFF",
                         "-DREXGLUE_ENABLE_FIDELITYFX=OFF",
                         # [acct2-decomp] 2026-11-05: Tracy only in the SDK's Debug builds (its CMake links
                         # TracyClient for every other configuration but Release, and the headers include it only
                         # with profiling), so a Release build had a TracyClient.dll nothing loads. Off unless
                         # asked for (BuildOptions.tracy, More options).
                         f"-DREXGLUE_ENABLE_TRACY={'ON' if self.o.tracy else 'OFF'}"],
                        cwd=self.sdk_src, env=self.tc.env)

    @staticmethod
    def _note_vanished(handle: Callable[[str], None], vanished: Optional[List[str]]) -> Callable[[str], None]:
        """[acct2-decomp] handle, also keeping the files CMake's install says it
        can't find in vanished: `file INSTALL cannot find` with the quoted path
        on the same line or the next one."""
        if vanished is None:
            return handle
        waiting = [False]

        def note(line: str) -> None:
            text = line.strip()
            if "file INSTALL cannot find" in text or waiting[0]:
                m = re.search(r'"([^"]+)"', text)
                waiting[0] = not m and not waiting[0]
                if m:
                    vanished.append(m.group(1))
            handle(line)
        return note

    @staticmethod
    def _note_failed(handle: Callable[[str], None], failed: Optional[List[str]]) -> Callable[[str], None]:
        """handle, also keeping ninja's "FAILED: <file>" lines in failed."""
        if failed is None:
            return handle

        def note(line: str) -> None:
            if line.startswith("FAILED:"):
                failed.append(line)
            handle(line)
        return note

    def _relay_inner_log(self, label: str) -> Callable[[str], None]:
        """Output of this tool running elsewhere (inside WSL): its progress line
        (redrawn with \\r) drives the progress bar, the rest goes to the log."""
        pat = re.compile(r"^\s*(\d+(?:\.\d+)?)% (.*)$")

        def handle(line: str) -> None:
            parts = [p for p in line.split("\r") if p.strip()]
            if not parts:
                return
            m = pat.match(parts[-1])
            if m:
                self.log.progress(float(m.group(1)) / 100, f"{label}: {m.group(2).strip()[:90]}")
            elif len(parts) == 1:
                self.log.output(parts[0])
        return handle

    def _ninja_progress(self, label: str) -> Callable[[str], None]:
        """Turn ninja's "[n/total] ..." lines into the progress bar; anything
        else (compiler diagnostics, failures) goes to the log."""
        pat = re.compile(r"^\[(\d+)/(\d+)\]\s*(.*)")

        def handle(line: str) -> None:
            m = pat.match(line)
            if m:
                done, total = int(m.group(1)), int(m.group(2))
                self.log.progress(done / max(total, 1), f"{label} {done}/{total}  {m.group(3)[-90:]}")
            elif line.strip():
                self.log.output(line)
        return handle

    # ------------------------------------------------------------------
    # 5. Recompile
    # ------------------------------------------------------------------
    @property
    def proj(self) -> Path:
        return self.work / "cod3"

    @property
    def own_kit(self) -> GameKit:
        """What this system's own version is made with (on Windows the SDK step finds it)."""
        if IS_WINDOWS:
            assert self.windows_kit
            return self.windows_kit
        assert self.tc
        return LinuxKit(self.tc.cc, self.tc.cxx, self.sdk_install)

    @property
    def proj_build(self) -> Path:
        """The build folder of this system's own version."""
        return self.proj / "out" / "build" / (WindowsKit if IS_WINDOWS else LinuxKit).build_name

    @property
    def trace_build_dir(self) -> Path:
        """The decomp trace version's own build folder (same project and translated code)."""
        return self.proj / "out" / "build" / TRACE_BUILD_DIR

    @staticmethod
    def _python_setting() -> str:
        """The Python for the build's own scripts: the one this tool runs on. Left to itself, CMake takes the newest
        it finds on the PC, on Windows from the registry, whatever that one is and whether it works."""
        return f"-DPython3_EXECUTABLE={common.console_python()}"

    def _configure_command(self, kit: GameKit, source: Path, build: Path, *settings: str) -> list:
        """The CMake command that configures a game project in the build folder `build`."""
        assert self.tc
        return [self.tc.cmake, "-S", source, "-B", build, "-G", "Ninja", *kit.configure_args(),
                f"-DCMAKE_MAKE_PROGRAM={self.tc.ninja}", self._python_setting(), *settings,
                *self._speed_args(build, kit.compilers(), native_link=kit.links_for_this_pc)]

    def _game_configure(self, build: Path, *extra: str, kit: Optional[GameKit] = None) -> list:
        """Call of Duty 3's configure command. `kit`: for another system than this one (_windows_sdk)."""
        return self._configure_command(kit or self.own_kit, self.proj, build, *self._rust_renderer_args(),
                                       *self._ngl_vk_args(), *extra)   # [acct2-bro] 2026-11-22 _ngl_vk_args

    def _start_over_if_unfit(self, kit: GameKit, source: Path, build: Path) -> None:
        """A build folder of a game project that was configured for another place, compiler or SDK starts over."""
        if kit.toolchain_file:
            self._start_over_if_stale(build, source=source, generator="Ninja", toolchain_file=kit.toolchain_file,
                                      sdk_prefix=kit.sdk_install)
        else:
            self._forget_other_compiler(build, source, generator="Ninja", sdk_prefix=kit.sdk_install)

    def _speed_args(self, build: Path, compilers: list, native_link: bool = True) -> list:
        """[waw-decomp/speed1] 2026-11-23: the CMake arguments that make this PC's build in `build`
        quicker: the linker, a compiler cache, the link pool (c3w/build_speed.py). compilers: the build's C
        and C++ compilers; native_link False for a build whose linker is not this PC's own."""
        assert self.tc
        return build_speed.cmake_args(build, compilers, self.tc.env, native_link=native_link, log=self.log)

    def _rust_renderer_args(self) -> list:
        """[rust-renderer] Where recomp/cmake/cod3_render.cmake finds the Rust
        renderer's library and cargo: the build folder is a copy of recomp/,
        so the project's engine/ isn't next to it. The library is linked when
        that cargo has the build's Rust target, else left out (the game's log
        says which; dev/agents/rust-renderer/).
        [f2-menus] 2026-11-11: that library is retired, so the setup tool passes
        COD3_RUST_RENDERER=OFF (also in a build folder configured before with AUTO);
        the native renderer is the Vulkan one (ngl_vk). Owner 08:36: 'It is now vulkan and then dx12.'"""
        # [waw-decomp] 2026-11-16 (rc2-paths): the project folder through its plain link (common.project_link) when
        # its path has characters a build tool chokes on: recomp/CMakeLists.txt adds ../ngl_vk from there
        from .common import project_link
        tool_root = project_link() / self.tool_root.name
        args = ["-DCOD3_RUST_RENDERER=OFF",  # [f2-menus] 2026-11-11 the retired renderer library is not built
                f"-DCOD3_ENGINE_DIR={rippers.engine_dir(tool_root)}"]  # [f2-menus] (was the only item)
        cargo = getattr(self.tc, "cargo", None)   # a toolchain without Rust has none
        if cargo:
            args.append(f"-DCOD3_CARGO={cargo}")
        return args

    # [acct2-bro] 2026-11-22 (owner 11-21 23:49 "Please fix the vulkan issue. It shouldn't be able to ship without the
    # native renderer."): the native renderer (ngl_vk) is built into every Call of Duty 3 this tool makes. Its
    # shaders need glslc, which a Windows PC has only with the Vulkan SDK; without it the game was built without
    # ngl_vk (both user reports, 11-18 and 11-21: "cod3: no ngl_vk (Vulkan headers or glslc missing)"). Now a
    # Windows build takes this PC's glslc by name, else Big Red One's: Khronos' glslang, a pinned download asked
    # with the rest (install_plan), through glslc.bat (bro_windows.ensure_glslc; CMake can't find a .bat by
    # name). The headers come from the SDK's install; recomp/CMakeLists.txt stops if either is still missing.
    def _glslc_names(self) -> Sequence[str]:
        """What the CMake files of the game this run compiles call the native renderer's glslc; () when it compiles
        none, or a game without that renderer (the ports have names of their own: x360_ports.py)."""
        return NGL_VK_GLSLC_NAMES if any(s.key == "recompile" for s in self.steps()) else ()

    def _ngl_vk_needs_glslang(self) -> bool:
        """Windows, compiling the game here, no glslc of its own and glslang not downloaded yet."""
        if not (IS_WINDOWS and self.native and self._glslc_names()) or system_glslc():
            return False
        from . import bro_windows
        return not bro_windows.have_download(self.tools_dir, "bro-glslang-win")

    def _ngl_vk_args(self) -> list:
        """The glslc CMake builds the native renderer's shaders with: [] on Linux (CMake finds the build
        package's), on Windows this PC's glslc or glslc.bat (glslang), under each name the build looks for."""
        names = self._glslc_names() if IS_WINDOWS and self.native else ()
        if not names:
            return []
        glslc = getattr(self, "_ngl_vk_glslc", None) or system_glslc()
        if glslc is None:
            from . import bro_windows
            glslc = bro_windows.ensure_glslc(self.tools_dir, None, self.log, self.cancel)
            self.log.info(f"The native renderer's shaders: glslang through {glslc} (no glslc on this PC).")
        self._ngl_vk_glslc = glslc
        return ngl_vk_glslc_args(glslc, names)

    def _check_sdk_used(self, build: Path, sdk_prefix: Optional[Path] = None) -> None:
        """[acct2-bro] 2026-11-22: the game was configured with this build's SDK (its cache's rexglue_DIR inside
        sdk_install). _forget_other_compiler starts a folder made with another SDK over before the configure, so a
        stop here is the setup tool's own fault (c3w/build_folder.py)."""
        try:
            cache = (build / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
        except OSError:
            return
        prefix = sdk_prefix or self.sdk_install
        other = build_folder.sdk_in_use_ok(cache, prefix, windows=IS_WINDOWS)
        if other:
            raise SetupError(f"The game was configured with the SDK at {other}, not this build's ({prefix}). "
                             "That is a fault of the setup tool, not your PC: on the Log page, press \"Make bug "
                             "report...\" and send the file it makes.")

    def _check_ngl_vk(self, build: Path) -> None:
        """[acct2-bro] 2026-11-22: the configured game has the native renderer (recomp/CMakeLists.txt's
        COD3_NGL_VK_BUILT; it stops by itself when it can't, this says it in the setup tool's words)."""
        try:
            cache = (build / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
        except OSError:
            return
        if "COD3_NGL_VK_BUILT:INTERNAL=OFF" in cache and "COD3_REQUIRE_NGL_VK:BOOL=OFF" not in cache and \
                "COD3_NGL_VK_WINDOWS:BOOL=OFF" not in cache:
            raise SetupError("The game was configured without its native renderer (ngl_vk): see the log for "
                             "what CMake didn't find (glslc or the Vulkan headers).")
        self.log.info("Native renderer (ngl_vk): in the build." if "COD3_NGL_VK_BUILT:INTERNAL=ON" in cache
                      else "Native renderer (ngl_vk): left out (COD3_REQUIRE_NGL_VK=OFF).")

    def recompile(self) -> None:
        assert self.tc
        # Template -> work tree. Only changed files are rewritten so ninja
        # rebuilds incrementally on a re-run.
        for src in self.template.rglob("*"):
            if src.is_dir() or "__pycache__" in src.parts:
                continue
            dst = self.proj / src.relative_to(self.template)
            if not dst.exists() or dst.read_bytes() != src.read_bytes():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(src, dst)
        # The recompiler only needs the executables, not the 6 GB of data.
        for rel in RECOMP_FILES:
            s, d = self.assets / rel, self.proj / "assets" / rel
            if not d.exists() or not same_bytes(s, d):  # [waw-decomp] 2026-11-16 the bytes, not only the size
                d.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(s, d)
        build_mp = self._copy_mp_xex()

        self._start_over_if_unfit(self.own_kit, self.proj, self.proj_build)   # [acct2-bro] 2026-11-22
        configure = self._game_configure(self.proj_build)
        self.log.info("Configuring the CoD3 project...")
        self.runner.run(configure, cwd=self.proj, env=self.tc.env)
        # Always run the translator target and configure again: both do
        # nothing when everything is current, and a translation that was cut
        # off (Cancel, a crash) would otherwise leave the project configured
        # without its 15 level libraries.
        # The codegen skips modules whose inputs (the disc's code, config/)
        # haven't changed, but an SDK patch can change what it writes (0027
        # did: every module's _pch.h). So after the SDK changed, every module
        # is translated again; files that come out the same keep their dates,
        # so only what really changed is compiled again.
        # [waw-decomp] 2026-11-16 Now "after the codegen tool or its inputs changed" (c3w/codegen_key.py), and
        # after any generated file was changed by hand: see _translate().
        self._translate()
        # Pick up the generated source lists and the 15 level DLL targets.
        self.runner.run(configure, cwd=self.proj, env=self.tc.env)
        self._check_sdk_used(self.proj_build)   # [acct2-bro] 2026-11-22
        if not self.native:
            self.log.info("Translated; this system's own version isn't wanted, so it isn't compiled.")
            return
        self._generated_current(configure)   # [waw-decomp] 2026-11-16 right before the compile
        self._check_ngl_vk(self.proj_build)   # [acct2-bro] 2026-11-22
        self.log.info(f"Compiling the recompiled game with {self.o.jobs} threads. This is the long part "
                      "(roughly 20-90 minutes depending on the CPU).")
        self.runner.run([self.tc.cmake, "--build", self.proj_build, "--parallel", str(self.o.jobs)],
                        cwd=self.proj, env=self.tc.env, quiet=True, line_filter=self._ninja_progress("CoD3"))
        if not (self.proj_build / exe_name("cod3")).exists():
            raise SetupError("The build finished but cod3 was not produced; see the log.")
        if build_mp and not (self.proj_build / exe_name("cod3mp")).exists():
            raise SetupError("The build finished but cod3mp (multiplayer) was not produced; see the log.")
        missing = missing_levels(self.proj_build)
        if missing:
            raise SetupError("The build finished without the level libraries for: " + ", ".join(missing) +
                             f". Delete {self.proj / 'generated'} and build again.")

    def _copy_mp_xex(self) -> bool:
        """Puts the multiplayer program's executable into the project when it
        is the known build, so the project builds cod3mp next to cod3
        (recomp/CMakeLists.txt adds recomp/mp/ when assets/codmp_xenonf.xex is
        there). Returns whether cod3mp will be built."""
        s, d = self.assets / MP_XEX, self.proj / "assets" / MP_XEX
        if not s.is_file():
            self.log.warn(f"No {MP_XEX} in the game files: building the campaign only (no multiplayer).")
            d.unlink(missing_ok=True)
            return False
        sha = sha1_file(s)
        if sha not in KNOWN_MP_XEX:
            self.log.warn("Building the campaign only, without multiplayer. "
                          + disc_programs.other_edition("cod3mp", MP_XEX, sha))
            d.unlink(missing_ok=True)
            return False
        if not d.exists() or not same_bytes(s, d):  # [waw-decomp] 2026-11-16 the bytes, not only the size
            d.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(s, d)
        return True

    def _codegen_projects(self) -> List[Path]:
        """[waw-decomp] 2026-11-16 The folders the codegen translates: the campaign's, and the multiplayer
        program's (recomp/mp/) when its executable is in the project, which is when recomp/CMakeLists.txt builds
        cod3mp."""
        return [self.proj] + ([self.proj / "mp"] if (self.proj / "assets" / MP_XEX).is_file() else [])

    def _translate(self) -> None:
        """[waw-decomp] 2026-11-16 The codegen, for the campaign and the multiplayer program side by side (one
        ninja call; they write separate folders, generated/ and mp/generated/; one after the other with 1 build
        thread). It skips modules whose own inputs haven't changed. Every module of a program is translated again
        (forget_codegen) when:
        - the codegen tool changed: the installed rexglue, the SDK libraries it loads and the SDK's app sources
          (codegen_key.tool_key; was: the whole SDK stamp, so any SDK patch translated everything again, 35-43 s,
          though nothing came out different), or the program's inputs did (its manifest, config tomls and the
          disc's executables, codegen_key.project_inputs; the codegen checks those itself too);
        - any generated file differs from what the codegen wrote last time (the manifest of every generated
          file's SHA-256 written after each run, codegen_key.generated_files_match), so a file changed by hand or
          left stale never survives into a build.
        Without a rexglue to take the tool's key from, the SDK stamp as before."""
        assert self.tc
        tool = codegen_key.tool_key(self.sdk_install, self.rexglue.name)
        keys = {}
        for proj in self._codegen_projects():
            label = "the multiplayer program" if proj.name == "mp" else "the campaign"
            keys[proj] = ({**tool, "inputs": codegen_key.project_inputs(proj)} if tool
                          else {"sdk": read_json(self.own_sdk.stamp(self.work))})
            if codegen_sdk_changed(proj, keys[proj]):
                why = "the codegen tool or its inputs changed"
            elif not codegen_key.generated_files_match(proj):
                why = "generated files differ from what the codegen wrote"
            else:
                continue
            if forget_codegen(proj):
                self.log.info(f"For {label}, {why} since the code was last translated, so all of it is translated "
                              "again (a minute or so).")
        targets = ["cod3_codegen"] + (["cod3mp_codegen"] if len(keys) > 1 else [])
        self.log.info("Translating the Xbox 360 PowerPC code to C++ (rexglue codegen"
                      + ("; the campaign and the multiplayer program (codmp_xenonf.xex) side by side"
                         if len(keys) > 1 else "") + "; quick when up to date)...")
        self.runner.run([self.tc.cmake, "--build", self.proj_build, "--target", *targets,
                         "--parallel", str(max(1, self.o.jobs))],
                        cwd=self.proj, env=self.tc.env)
        for proj, key in keys.items():
            write_json(proj / "generated" / CODEGEN_SDK_STAMP, key)
            codegen_key.write_generated_manifest(proj)
            # [portable-1221] 2026-12-22 which disc the code is from: the game compares it at its start
            if proj.name == "mp":
                disc_programs.record("cod3mp", proj / "generated", self.proj / "assets" / MP_XEX)
            else:
                disc_programs.record("cod3", proj / "generated", self.proj / "assets" / "default.xex")

    def _generated_current(self, configure: Optional[list] = None) -> None:
        """[waw-decomp] 2026-11-16 Right before a compile: every generated file still has the bytes the codegen
        wrote (its manifest); otherwise the code is translated again first (and the game configured again with
        `configure`, when given, for its generated source lists)."""
        changed = [p for p in self._codegen_projects() if not codegen_key.generated_files_match(p)]
        if not changed:
            return
        self.log.warn("Generated code changed since the codegen wrote it (" +
                      ", ".join(str(p / "generated") for p in changed) + "); translating it again before the compile.")
        self._translate()
        if configure:
            self.runner.run(configure, cwd=self.proj, env=self.tc.env)

    # ------------------------------------------------------------------
    # 6. Package
    # ------------------------------------------------------------------
    def _binaries(self, build: Optional[Path] = None, kit: Optional[GameKit] = None) -> List[Path]:
        """The game's files in a build folder of it: the campaign, the multiplayer program when it was built, the
        libraries next to them and everything those need (_with_libraries). build: another folder than this system's
        own version (the decomp trace version); kit: what that one was made with."""
        kit = kit or self.own_kit
        folder = build or self.proj_build
        programs = [folder / kit.program_file("cod3"), folder / kit.program_file("cod3mp")]
        return self._with_libraries(kit, programs[:1] + [p for p in programs[1:] if p.exists()], "The game")

    def _with_libraries(self, kit: GameKit, programs: List[Path], game: str) -> List[Path]:
        """`programs` and all they need to start on another PC: the libraries their build left next to them, the
        SDK's GPU plugin, and whatever those need from the SDK and the compiler's own runtime, following every
        import table. Stops when one is nowhere, since the game couldn't start without it."""
        folders = list(dict.fromkeys(p.parent for p in programs))
        built = {lib.name: lib for folder in reversed(folders) for lib in kit.libraries_built_in(folder)}
        start = self._with_gpu_plugin(kit, programs + sorted(built.values(), key=lambda lib: lib.name), folders)
        files, missing = binaries.gather(start, [*folders, *kit.library_folders()], kit.system_library_check())
        added = [f.name for f in files[len(start):]]
        if added:
            self.log.info("Also packing, needed by the game: " + ", ".join(added))
        if missing:
            raise SetupError(kit.missing_text(game, missing))
        return files

    def _with_gpu_plugin(self, kit: GameKit, files: List[Path], build_folders: List[Path]) -> List[Path]:
        """`files` plus the SDK's GPU plugin. The game loads it by name at startup, so no import table names it: the
        build copies it next to the executable, and if that copy is missing (an SDK-only rebuild) it is taken from
        the SDK's install folder. Without it the game stops at startup ("Failed to load GPU plugin")."""
        windows = kit.system == "windows"
        installed = binaries.find_gpu_plugin(binaries.GPU_PLUGIN, kit.library_folders(), windows)
        for folder in build_folders if installed else ():
            self._refresh_staged_gpu_plugin(folder, installed)  # [claude-9b] 2026-10-27
        search = [*build_folders, *kit.library_folders()]
        plugin = binaries.find_gpu_plugin(binaries.GPU_PLUGIN, search, windows)
        if not plugin:
            names = " or ".join(binaries.gpu_plugin_names(binaries.GPU_PLUGIN, windows))
            raise SetupError(f"The GPU plugin ({names}) is in neither the build nor the SDK's install folder "
                             f"({', '.join(str(s) for s in search)}); the game can't start without it.")
        if plugin.name in {f.name for f in files}:
            return files
        return files[:1] + [plugin] + files[1:]

    def _refresh_staged_gpu_plugin(self, build_folder: Path, installed: Path) -> None:
        """[claude-9b] 2026-10-27 The build copies the GPU plugin next to the executable only when the game links, so
        after an SDK-only rebuild (an SDK patch, no game source changed) that copy is the old plugin, and it is found
        first (claude-9b-test: a test build of SDK patch 0126 packed the plugin from hours before). The SDK's
        installed plugin is the one its last build made: when the build folder's copy differs, it is copied in."""
        staged = build_folder / installed.name
        if staged.is_file() and staged.read_bytes() != installed.read_bytes():
            shutil.copy2(installed, staged)
            self.log.info(f"GPU plugin: the build's copy of {installed.name} was older than the SDK's; copied in "
                          f"{installed}")

    def _text_languages(self) -> None:
        """[acct2-ocr] The text language packs, film cards and their fonts (<project>/assets/text,
        made on this PC and kept out of git) go where the game reads them (<output>/assets/text:
        text_language/film_text/font_fill/text_overlay's GameDataRoot). Called by package (every
        build of the game, binaries-only too) and finish. Without the folder the game keeps its
        own text, so a copy of the tool without it just skips this."""
        from .common import project_dir
        text_src = project_dir() / "assets" / "text"
        if text_src.is_dir() and self.assets.is_dir():
            shutil.copytree(text_src, self.assets / "text", dirs_exist_ok=True)
            self.log.info(f"Text languages: {text_src} -> {self.assets / 'text'}")

    def _map_pack_upkeep(self) -> None:
        """[acct2-bro] Call of Duty 3 map packs added with an older setup tool: move each to the
        folder name the game mounts it under, and give it its header (c3w/addons.py: ensure_names,
        then ensure_headers; why, at the top of that file). Called by finish. A problem here only
        goes to the log: the packs can be added again from Set up."""
        from . import addons
        try:
            moved = addons.ensure_names(self.out, self.log)
            written = addons.ensure_headers(self.out, self.log)
        except (OSError, SetupError) as e:
            self.log.warn(f"Map packs: {e}")
            return
        if moved or written:
            self.log.info(f"Map packs: {moved} moved to their pack number's name, {written} headers written")

    def package(self) -> None:
        self._text_languages()   # [acct2-ocr]
        bins = self._binaries()
        if IS_LINUX and self.o.appimage and self._appimage(bins):
            self._remove_other_linux_layout(appimage=True)
            return
        bindir = self.out / "bin"
        bindir.mkdir(parents=True, exist_ok=True)
        for f in bins:
            try:
                shutil.copy2(f, bindir / f.name)
            except OSError as e:
                if not IS_WINDOWS:
                    raise
                raise SetupError(f"Couldn't replace {bindir / f.name} ({e}). Windows keeps a running program's "
                                 "files locked: close Call of Duty 3 (and anything else using that folder, an "
                                 "antivirus scan or OneDrive included), then press Build again.") from None
        self.exe_rel = f"bin/{exe_name('cod3')}"
        db = self._controller_db(bindir)   # [rexglue-native-input]
        icon = [] if IS_WINDOWS else packaging.write_window_icon(bindir, self.title_png())
        self.packed["windows" if IS_WINDOWS else "linux"] = [f"bin/{f.name}" for f in bins] + [f"bin/{n}" for n in db + icon]
        mp = (bindir / exe_name("cod3mp")).exists()
        if IS_WINDOWS:
            self._brand_windows([bindir / "cod3.exe", bindir / "cod3mp.exe"])   # [pkg-1215]
            self._windows_shortcut(bindir / "cod3.exe", self.out / "Call of Duty 3.lnk")
            if mp:
                self._windows_shortcut(bindir / "cod3mp.exe", self.out / "Call of Duty 3 Multiplayer.lnk")
        else:
            self._write_linux_launchers(appimage=False, mp=mp)
            self._remove_other_linux_layout(appimage=False)
        self.log.info(f"Game executable: {self.out / self.exe_rel}")

    def _controller_db(self, bindir: Path) -> List[str]:
        """[rexglue-native-input] 2026-11-16 (owner 14:27, SDL_GameControllerDB): the controller mappings shipped
        with the game, data/input/gamecontrollerdb.txt with its zlib LICENSE beside it (as gamecontrollerdb-LICENSE.txt),
        copied next to the programs, where the SDK reads them at start (hid_mappings_file, SDK patch 0078). Never
        stops the build: without them the game has SDL's own mappings and the player's userdata/ file."""
        src = self.tool_root / "data" / "input"
        copied: List[str] = []
        for name, target in (("gamecontrollerdb.txt", "gamecontrollerdb.txt"),
                             ("LICENSE", "gamecontrollerdb-LICENSE.txt")):
            try:
                shutil.copy2(src / name, bindir / target)
                copied.append(target)
            except OSError as e:
                self.log.warn(f"Controller mappings: couldn't copy {src / name} to {bindir} ({e}); the game uses "
                              "SDL's own mappings and userdata/gamecontrollerdb.txt")
        return copied

    def _write_linux_launchers(self, appimage: bool, mp: bool) -> None:
        """'Call of Duty 3.sh', and 'Call of Duty 3 Multiplayer.sh' when
        multiplayer was built, start this build's game (bin/ or the AppImage);
        a multiplayer launcher an earlier build left goes when there is none."""
        for program, name in LINUX_LAUNCHERS:
            path = self.out / name
            if program == "cod3" or mp:
                path.write_text(linux_launcher(program, appimage), encoding="utf-8")
                path.chmod(0o755)
            elif is_own_launcher(path):
                path.unlink()

    def _remove_other_linux_layout(self, appimage: bool) -> None:
        """Removes what an earlier build made the other way (stale_linux_files),
        only inside the output folder; bin/ goes when nothing else is in it."""
        stale = [f for f in stale_linux_files(self.out, appimage) if is_within(f, self.out)]
        for f in stale:
            f.unlink(missing_ok=True)
        if not appimage:   # [portable-1221] and the copy a PC without FUSE unpacked from that AppImage
            packaging.UnpackedAppImage(self.out / APPIMAGE_NAME).remove()
        if stale:
            self.log.info(f"Removed the {'plain bin/ folder' if appimage else 'AppImage'} an earlier build made "
                          f"({len(stale)} file{'s' if len(stale) != 1 else ''}): this build's "
                          f"{'AppImage' if appimage else 'bin/ folder'} replaces it.")
        if appimage:
            try:
                (self.out / "bin").rmdir()
            except OSError:
                pass   # not there, or other files in it

    def _appimage(self, bins: List[Path]) -> bool:
        tool = deps.find_appimagetool(self.tools_dir, self.runner, self.log, self.cancel)
        if not tool:
            self.log.warn("No appimagetool; installing as a plain folder instead.")
            return False
        # [pkg-1215] 2026-12-15 made by the packager every game uses (c3w/packaging.py), with the disc's own title
        # picture as its icon. COD3_PROGRAM picks the program: the campaign, or multiplayer (cod3mp) when one
        # starts the other (recomp/src/game/relaunch.cpp sets it).
        spec = packaging.AppImageSpec(APPIMAGE_NAME, "cod3", "Call of Duty 3 (recomp)", ["cod3", "cod3mp"],
                                      selector="COD3_PROGRAM")
        maker = packaging.AppImageMaker(tool, self.work, self.runner.run, self.log.warn, binaries.elf_section_end)
        target = self.out / APPIMAGE_NAME
        if not maker.make(spec, bins, self.title_png(), target, env=self.tc.env if self.tc else None,
                          extra=self._controller_db):   # [rexglue-native-input] inside, next to the programs
            self.log.warn("appimagetool failed; installing as a plain folder instead.")
            return False
        self._write_linux_launchers(appimage=True, mp=any(Path(b).name == "cod3mp" for b in bins))
        packaging.write_icon_files(self.out, "cod3", self.title_png())
        self.exe_rel = target.name
        self.packed["linux"] = [target.name]
        self.log.info(f"Game executable: {target}")
        return True

    # [pkg-1215] 2026-12-15 (owner 20:22 "when ripping the discs use the box art as the icon", 20:22:42 "for
    # appimages and exes"): the picture the player's own disc carries for the dashboard (its XDBF title image),
    # read with the SDK's rexglue, is every program's icon: the AppImage's and each .exe's. Nothing is shipped;
    # without one that reads, the tool's own drawn icon (make_icon_png).
    def _title_xex(self) -> Optional[Path]:
        return self.assets / "default.xex"

    def title_png(self) -> bytes:
        cached = getattr(self, "_title_png_bytes", None)
        if cached is None:
            cached = self._read_title_png() or make_icon_png()
            self._title_png_bytes = cached
        return cached

    def _read_title_png(self) -> Optional[bytes]:
        xex = self._title_xex()
        rexglue = self.rexglue
        if not xex or not xex.is_file() or not rexglue.is_file():
            self.log.warn("No disc title picture to read (the SDK's rexglue or the disc program isn't there); the "
                          "setup tool's own icon is used.")
            return None
        scratch = packaging.scratch_dir(self.work)
        env = self.tc.env if self.tc else None
        try:
            png = packaging.TitleArt.from_xex(rexglue, xex, scratch,
                                              lambda cmd: self.runner.run(cmd, env=env, check=False, quiet=True))
        except SetupError as e:
            self.log.warn(f"The disc's title picture couldn't be read ({e}); the setup tool's own icon is used.")
            png = None
        finally:
            shutil.rmtree(scratch, ignore_errors=True)
        if png:
            self.log.info(f"Icon: the disc's own title picture ({xex.name}).")
        return png

    def _brand_windows(self, exes: List[Path]) -> None:
        """[pkg-1215] the disc's picture as each built .exe's icon (Explorer, the taskbar, shortcuts)."""
        exes = [e for e in exes if e.is_file()]
        if exes:
            with_icon = packaging.brand_windows_programs(exes, self.title_png(), self.log.warn)
            if with_icon:
                self.log.info(f"Icon set on {', '.join(e.name for e in with_icon)}.")

    def _windows_shortcut(self, target: Path, link: Path) -> None:
        try:
            windows_shortcut.create(target, link)
        except OSError as e:
            self.log.warn(f"No shortcut {link.name} this time ({e}); the game itself is {target}.")

    # ------------------------------------------------------------------
    # 7a. The decomp trace version (optional; docs/DECOMP_TRACE.md)
    # ------------------------------------------------------------------
    def trace_game(self) -> None:
        """This system's game once more with COD3_DECOMP_TRACE (every game
        function notes when it first runs and who calls it), in a build folder
        of its own from the same translated code, into <output>/bin-trace/. It
        uses the normal game's files and userdata; the normal game is
        unchanged. Optional: if it fails, the normal game is unaffected and
        the reason is logged."""
        try:
            self._trace_game()
        except Cancelled:
            raise
        except Exception as e:  # noqa: BLE001 - a compile or copy failure, reported the same way
            self.log.warn(f"The decomp trace version wasn't made: {e}")

    def _trace_game(self) -> None:
        assert self.tc
        build = self.trace_build_dir
        self._start_over_if_unfit(self.own_kit, self.proj, build)   # [acct2-bro]
        # [waw-decomp] 2026-11-16 The generated code as the codegen wrote it (the recompile step, which always runs
        # first, checked it and translated again when needed). This build leaves the normal build folder alone, so
        # here it only checks: anything else stops it, and the next build translates the code again first.
        if codegen_key.generated_files_stale(self.proj):
            raise SetupError("the generated code changed since the codegen wrote it; build again (the recompile "
                             "step translates it again first)")
        self.log.info("Configuring the decomp trace version (its own build folder)...")
        # Only the campaign program is traced; the multiplayer program is not built here.
        self.runner.run(self._game_configure(build, "-DCOD3_DECOMP_TRACE=ON", "-DCOD3_BUILD_MP=OFF"),
                        cwd=self.proj, env=self.tc.env)
        self._check_sdk_used(build)   # [acct2-bro] 2026-11-22
        self.log.info(f"Compiling the decomp trace version with {self.o.jobs} threads. It compiles the whole "
                      "game once more, so it takes about as long as the normal game did.")
        self.runner.run([self.tc.cmake, "--build", build, "--parallel", str(self.o.jobs)],
                        cwd=self.proj, env=self.tc.env, quiet=True, line_filter=self._ninja_progress("Trace"))
        if not (build / exe_name("cod3")).exists():
            raise SetupError("its build finished but cod3 was not produced; see the log")
        missing = missing_levels(build)
        if missing:
            raise SetupError("its build finished without the level libraries for: " + ", ".join(missing))
        bins = self._binaries(build)
        bindir = self.out / TRACE_BIN_DIR
        bindir.mkdir(parents=True, exist_ok=True)
        for f in bins:
            try:
                shutil.copy2(f, bindir / f.name)
            except OSError as e:
                raise SetupError(f"couldn't replace {bindir / f.name} ({e}); close the trace version of the game "
                                 "and build again") from None
        self.trace_exe_rel = f"{TRACE_BIN_DIR}/{exe_name('cod3')}"
        self.packed["trace"] = [f"{TRACE_BIN_DIR}/{f.name}" for f in bins]
        if IS_WINDOWS:
            self._windows_shortcut(bindir / "cod3.exe", self.out / "Call of Duty 3 (decomp trace).lnk")
        else:
            launcher = self.out / "Call of Duty 3 (decomp trace).sh"
            launcher.write_text(f'#!/bin/sh\ncd "$(dirname "$0")" && exec ./{TRACE_BIN_DIR}/cod3 "$@"\n',
                                encoding="utf-8")
            launcher.chmod(0o755)
        self.log.info(f"Decomp trace version: {self.out / self.trace_exe_rel} (same game files and settings; "
                      "its traces go to userdata/decomp_trace/, see docs/DECOMP_TRACE.md)")

    # ------------------------------------------------------------------
    # 7b. The Windows version, built on Linux (optional)
    # ------------------------------------------------------------------
    def windows_game(self) -> None:
        """Builds cod3.exe with llvm-mingw into <output>/bin-windows/. Optional:
        if it fails, the Linux game is unaffected and the reason is logged."""
        try:
            self._windows_game()
        except Cancelled:
            raise
        except Exception as e:  # noqa: BLE001 - network, unpacking, links: all reported the same way
            if not self.native:   # it was the only version asked for
                raise SetupError(f"The Windows version wasn't made: {e}") from e
            self.log.warn(f"The Windows version wasn't made: {e}")

    def _windows_game(self) -> None:
        self._windows_cod3(self._windows_sdk())   # [waw-decomp] split out for the ports

    def _windows_sdk(self) -> WindowsKit:
        """[waw-decomp] 2026-11-09 The SDK for Windows (llvm-mingw), built when what goes into it changed. Split out
        of _windows_game so Call of Duty 2, World at War and Call of Duty 4 (c3w/x360_ports.py) build against the same
        one. [portable-1221] 2026-12-22 On Windows it is the SDK step itself (sdk())."""
        assert self.tc
        toolchain_bin = deps.fetch_portable(deps.llvm_mingw_key(), self.tools_dir, self.runner, self.log, self.cancel)
        toolchain = self._mingw_files(toolchain_bin)
        build = sdk_builds.FOR_WINDOWS
        # Patches only the Windows build needs (patches/mingw) go on last. They are kept out of the main list (and out
        # of the fork's cod3 branch) so they never touch the Linux SDK's headers, which would make the Linux game
        # rebuild from scratch. It is the Linux SDK's checkout (already built and installed by now), put back to the
        # pinned commit first; the next Linux SDK build starts clean again.
        if build.is_current(self.sdk_src, self.work, self._sdk_stamp_data(build)):
            self.log.info("ReXGlue SDK for Windows already built.")
        else:
            self._make_sdk(build, "SDK for Windows", lambda folder: self._configure_windows_sdk(folder, toolchain))
        self.windows_kit = WindowsKit(toolchain, toolchain_bin, build.install_folder(self.sdk_src), self.rexglue)
        return self.windows_kit

    def _mingw_files(self, toolchain_bin: Path) -> Path:
        """llvm-mingw's CMake toolchain file and extra header folder in the work folder; returns the former.
        [waw-decomp] 2026-11-16 They are written anew every time; the ones whose bytes come out the same get their
        dates back (151 of the Windows SDK's files include crtversion.h, which was recompiled at every Windows SDK
        build because of the new date alone)."""
        mingw_dir = self.work / "mingw"
        before = sdk_dates.snapshot(sorted((mingw_dir / "include").glob("*")) + [mingw_dir / "toolchain.cmake"])
        safe_rmtree(mingw_dir / "include", self.work, self.protected, self.log)
        toolchain = cross.prepare(self.work, toolchain_bin, self.tool_root / "cross" / "mingw" / "include",
                                  self.sdk_src)
        sdk_dates.restore_unchanged(before)
        return toolchain

    def _configure_windows_sdk(self, build_dir: Path, toolchain: Path) -> None:
        assert self.tc
        install = sdk_builds.FOR_WINDOWS.install_folder(self.sdk_src)
        self._start_over_if_stale(build_dir, source=self.sdk_src, toolchain_file=toolchain)   # [acct2-bro]
        self.log.info("Configuring the SDK for Windows (llvm-mingw)...")
        self.runner.run([self.tc.cmake, "-S", self.sdk_src, "-B", build_dir, "-G", "Ninja",
                         f"-DCMAKE_MAKE_PROGRAM={self.tc.ninja}", self._python_setting(),
                         *cross.sdk_configure_args(toolchain, install, tracy=self.o.tracy)],
                        cwd=self.sdk_src, env=self.tc.env)

    def _windows_cod3(self, kit: WindowsKit) -> None:
        """Call of Duty 3 for Windows, made on Linux. [waw-decomp] split out unchanged."""
        assert self.tc
        # The Linux rexglue runs the codegen (same output).
        build = self.proj / "out" / "build" / kit.build_name
        self._generated_current()   # [waw-decomp] 2026-11-16 the generated code as the codegen wrote it
        self._start_over_if_unfit(kit, self.proj, build)   # [acct2-bro] 2026-11-22
        self.log.info("Configuring the Windows version of the game...")
        self.runner.run(self._game_configure(build, kit=kit), cwd=self.proj, env=self.tc.env)
        self._check_sdk_used(build, kit.sdk_install)   # [acct2-bro] 2026-11-22
        self.log.info(f"Compiling the Windows version with {self.o.jobs} threads (about as long as the Linux one)...")
        self.runner.run([self.tc.cmake, "--build", build, "--parallel", str(self.o.jobs)], cwd=self.proj,
                        env=self.tc.env, quiet=True, line_filter=self._ninja_progress("CoD3 (Windows)"))
        if not (build / "cod3.exe").exists():
            raise SetupError("the build finished but cod3.exe was not produced; see the log.")

        # Pack it: the game's DLLs, the GPU plugin, the SDK's runtime DLL and llvm-mingw's C++ runtime (libc++,
        # libunwind). Direct3D 12, DXGI and the Vulkan loader are Windows' own (under Wine/Proton: vkd3d-proton and
        # winevulkan), so they aren't packed; the DLLs that are packed are listed in the log.
        files = self._binaries(build, kit)
        bindir = self.out / "bin-windows"
        if bindir.exists():
            safe_rmtree(bindir, self.out, [p for p in self.protected if p != self.out], self.log)
        bindir.mkdir(parents=True)
        for f in files:
            shutil.copy2(f, bindir / f.name)
        db = self._controller_db(bindir)   # [rexglue-native-input]
        self._brand_windows([bindir / "cod3.exe", bindir / "cod3mp.exe"])   # [pkg-1215]
        self.windows_exe_rel = "bin-windows/cod3.exe"
        self.packed["windows"] = [f"bin-windows/{f.name}" for f in files] + [f"bin-windows/{n}" for n in db]
        self.log.info("Windows files: " + ", ".join(f.name for f in files))
        self.log.info(f"Windows version: {bindir / 'cod3.exe'} ({len(files)} files). Copy the whole output folder "
                      "to a Windows PC and start bin-windows\\cod3.exe; it uses the same assets/ and userdata/.")

    # ------------------------------------------------------------------
    # 7c. The Linux version, built on Windows inside WSL 2 (optional)
    # ------------------------------------------------------------------
    def linux_in_wsl(self) -> None:
        """Builds the AppImage in a private Ubuntu under WSL 2 (c3w/wsl.py),
        reading the game files extracted above and writing into the same
        output folder. Optional: if WSL isn't ready or the build fails, the
        reason is logged and the rest is unaffected."""
        try:
            self._linux_in_wsl()
        except Cancelled:
            raise
        except Exception as e:  # noqa: BLE001
            if not self.native:   # it was the only version asked for
                raise SetupError(f"The Linux version wasn't made: {e}") from e
            self.log.warn(f"The Linux version wasn't made: {e}")

    def _linux_in_wsl(self) -> None:
        from . import wsl as wsl_mod
        w = wsl_mod.Wsl(self.runner, self.log, self.cancel)
        w.check()
        self.used_wsl = True   # from here on the build Ubuntu may exist; cleanup removes it
        w.ensure_distro(self.work / "wsl", self.tools_dir / "downloads")
        # Python inside the build Ubuntu (Canonical's image has it; this is a fallback).
        w.run_root(["sh", "-c", "command -v python3 >/dev/null || "
                                "(apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y python3)"])
        tool = wsl_mod.to_wsl_path(self.tool_root)
        args = ["python3", "-u", "cod3_waw_setup.py", "build", "--binaries-only", "--linux",
                "--iso", wsl_mod.to_wsl_path(self.assets), "--output", wsl_mod.to_wsl_path(self.out),
                "--work", wsl_mod.WORK_INSIDE, "--jobs", str(self.o.jobs), "--no-waw",
                "--yes"]   # approved here, with the build Ubuntu (deps.wsl_install)
        if not self.o.appimage:
            args.append("--no-appimage")
        if self.o.keep_sdk or not self.o.cleanup:
            args.append("--keep-sdk")
        if not self.o.install_deps:
            args.append("--no-install-deps")
        if self.o.force_unknown_iso:
            args.append("--force")
        if self.o.skip_dep_check:
            args.append("--skip-dep-check")
        self.log.info("Building the Linux version inside WSL (its own SDK and compile; about as long as the "
                      "Windows one)...")
        started = time.time() - 2
        rc = w.run_root(args, cwd_linux=tool, quiet=True, line_filter=self._relay_inner_log("Linux (WSL)"))
        # Only what this run wrote counts (an AppImage from an earlier build
        # may still be there).
        fresh = [p for p in (self.out / APPIMAGE_NAME, self.out / "bin" / "cod3")
                 if p.exists() and p.stat().st_mtime >= started]
        if rc != 0 or not fresh:
            raise SetupError(f"the build inside WSL stopped (exit code {rc}); see the log above.")
        self.used_wsl = True
        self.linux_exe_rel = fresh[0].relative_to(self.out).as_posix()
        self.log.info(f"Linux version: {self.out / self.linux_exe_rel}. On Linux, start it from the same "
                      "output folder (it uses the same assets/ and userdata/).")

    # ------------------------------------------------------------------
    # 8. Finish
    # ------------------------------------------------------------------
    def finish(self) -> None:
        (self.out / "userdata").mkdir(exist_ok=True)
        self._text_languages()   # [acct2-ocr]
        self._map_pack_upkeep()  # [acct2-bro]
        manifest_path = self.out / "cod3_waw.json"
        manifest = read_json(manifest_path)
        # Each version's executable, relative to the output folder. "cod3_exe"
        # (older launchers) is the version for the system that built it.
        linux_exe = (self.exe_rel if IS_LINUX else self.linux_exe_rel) or manifest.get("cod3_exe_linux")
        windows_exe = (self.exe_rel if IS_WINDOWS else self.windows_exe_rel) or manifest.get("cod3_exe_windows")

        def packed(system: str, built_elsewhere: Optional[str]) -> Optional[List[str]]:
            # Each version's files, for the check in c3w/repair.py: this run's
            # list, else the last one, unless that version was rebuilt
            # without a list (inside WSL).
            if system in self.packed:
                return self.packed[system]
            return None if built_elsewhere else manifest.get(f"cod3_files_{system}")
        manifest.update({
            "tool_version": TOOL_VERSION,
            "built": time.strftime("%Y-%m-%d %H:%M:%S"),
            "platform": host_triple(),
            "cod3_exe": self.exe_rel or manifest.get("cod3_exe"),
            "cod3_exe_linux": linux_exe,
            "cod3_exe_windows": windows_exe,
            "cod3_files_linux": packed("linux", self.linux_exe_rel),
            "cod3_files_windows": packed("windows", None),
            # The decomp trace version (bin-trace/), when this or an earlier build made it.
            "cod3_trace_exe": self.trace_exe_rel or (manifest.get("cod3_trace_exe")
                                                     if (self.out / TRACE_BIN_DIR).is_dir() else None),
            "cod3_files_trace": packed("trace", None) if (self.out / TRACE_BIN_DIR).is_dir() else None,
            "cod3_data": COD3_DATA.as_posix(),
            # The upscaled PNGs (any scale), under their old name if a
            # textures_2x folder from an earlier build wasn't renamed.
            "cod3_textures_upscaled": next(
                ((COD3_DATA / name).as_posix() for name in (upscale.OUTPUT_NAME, upscale.LEGACY_OUTPUT_NAME)
                 if (self.out / COD3_DATA / name).is_dir()), None),
            # The HD texture pack the game reads (found by the game itself in
            # data/cod3/hd_textures; recorded here for the launcher and tools).
            "cod3_hd_textures": ((COD3_DATA / upscale.PACK_NAME).as_posix()
                                 if upscale.pack_ready(self.out / COD3_DATA / upscale.PACK_NAME) else None),
            # The player's own texture pack (c3w/user_textures.py), found by
            # the game in data/cod3/user_textures.
            "cod3_user_textures": ((COD3_DATA / user_textures.PACK_NAME).as_posix()
                                   if user_textures.pack_keys(self.out / COD3_DATA) else None),
            # (A repair that doesn't rip World at War keeps what the last rip used.)
            "waw_source": ({"kind": self.waw.kind, "path": str(self.waw.path) if self.waw.path else None}
                           if self._runs("waw") or "waw_source" not in manifest else manifest["waw_source"]),
            "waw_data": waw.OUTPUT_DATA.as_posix() if self.waw_ripped else manifest.get("waw_data"),
            "ripper": f"tools/{exe_name('rip')}",
            # The commit the SDK was built from: the project's fork, or the
            # official one when its patch files were applied instead.
            "sdk_commit": (read_json(self.own_sdk.stamp(self.work)).get("fork") or SDK_COMMIT)
                          if self.o.build_recomp else manifest.get("sdk_commit"),
        })
        manifest.pop("waw_original", None)   # from tool 1.x
        manifest.pop("waw_copy", None)
        write_json(manifest_path, manifest)

        # A copy of this tool, so the output folder has its own launcher /
        # map installer even after the setup tool folder is gone.
        launcher = self.out / "launcher"
        # data/: the insignia list the launcher's "Build user texture pack" uses.
        # [setup-layout] 2026-12-07 (review round 2) lists/ too: the user pack's insignia list, the built-in censor's
        # regions and the censored-campaign levels are read from there, and were empty in the standalone launcher.
        for item in ("cod3_waw_setup.py", "c3w", "data", "lists"):
            src = self.tool_root / item
            dst = launcher / item
            if not src.exists():
                continue
            if src.is_dir():
                shutil.copytree(src, dst, dirs_exist_ok=True, ignore=shutil.ignore_patterns("__pycache__"))
            else:
                launcher.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
        # Both launchers: the output folder may hold both versions and be
        # copied to the other system.
        (self.out / "Launcher.bat").write_bytes(launcher_bat(*launcher_pythons(self.out)).encode(BAT_ENCODING))
        sh = self.out / "Launcher.sh"
        # [rexglue-native-platform] 2026-11-16: LF on both systems (this launcher is copied to Linux; written in
        # text mode on Windows it got CR LF, and sh stops at the first line's \r).
        sh.write_bytes('#!/bin/sh\ncd "$(dirname "$0")" && exec python3 launcher/cod3_waw_setup.py --launcher "$@"\n'
                       .encode("utf-8"))
        if not IS_WINDOWS:
            sh.chmod(0o755)
        built = [f"Linux: {linux_exe}" if linux_exe else "", f"Windows: {windows_exe}" if windows_exe else ""]
        if any(built):
            self.log.info("Game versions in the output folder: " + "; ".join(b for b in built if b))
        self.log.info(f"Launcher: {self.out / ('Launcher.bat' if IS_WINDOWS else 'Launcher.sh')}")

    # ------------------------------------------------------------------
    # 9. Cleanup
    # ------------------------------------------------------------------
    def cleanup(self) -> None:
        if not self.o.cleanup:
            self.log.info(f"Keeping the work folder ({self.work_real}) as requested.")
            return
        if self.log.file and is_within(self.log.file, self.work_real):
            self.log.close()
            self.log.file = None  # the log couldn't move to the output folder; it goes with the work folder
        if IS_WINDOWS and (self.used_wsl or (self.work / "wsl").exists()):
            # The build Ubuntu's disk is in work/wsl; WSL has to let go of it first.
            if self.o.keep_sdk:
                self.log.info("Keeping the build Ubuntu in WSL for faster rebuilds.")
            else:
                from . import wsl as wsl_mod
                try:
                    wsl_mod.Wsl(self.runner, self.log, self.cancel).unregister()
                except SetupError as e:
                    self.log.warn(f"Couldn't remove the build Ubuntu from WSL ({e}); remove it with "
                                  f"'wsl --unregister {wsl_mod.DISTRO}'.")
        # tools/ always stays: the downloaded tools, Rust and (Windows) Python
        # live there, so the next build needn't download them again.
        keep = {"tools", WORK_MARKER} | ({"rexglue-sdk", "sdk.stamp.json", "sdk-mingw.stamp.json", "rust-target",
                                          "wsl"} if self.o.keep_sdk else set())
        if not owns_work_dir(self.work_real):
            self.log.warn(f"{self.work_real} isn't marked as this tool's work folder; nothing in it was deleted.")
            return
        for child in list(self.work.iterdir()):
            if child.name in keep:
                continue
            if child.is_dir():
                safe_rmtree(child, self.work, self.protected, self.log)
            else:
                child.unlink(missing_ok=True)
        if self.o.keep_sdk:
            build = self.sdk_src / "out" / "build"
            if build.exists():
                safe_rmtree(build, self.work, self.protected, self.log)  # the install tree is enough
        else:
            remove_build_link(self.work, self.work_real)
        self.log.info("Temporary files removed. The CoD3 ISO and the World at War files were not touched. "
                      f"The downloaded tools stay in {self.work_real / 'tools'} for the next build.")


# cmd reads a .bat in the console's (OEM) code page.
BAT_ENCODING = "oem" if IS_WINDOWS else "utf-8"


def launcher_pythons(output: Path) -> List[str]:
    """[portable-1221] 2026-12-22 Where Launcher.bat finds the Python this tool runs on: by its place seen from the
    output folder, which still holds after the project folder was moved, then by its full path, which holds when only
    the output folder was. One that cmd couldn't spell in a .bat is left out."""
    if not IS_WINDOWS or not sys.executable:
        return []
    python = Path(sys.executable).with_name("pythonw.exe")
    places = [str(python)]
    try:
        places.insert(0, os.path.relpath(python, output))
    except ValueError:   # on another drive
        pass
    return [p for p in places if p.encode(BAT_ENCODING, "replace").decode(BAT_ENCODING) == p]


def launcher_bat(*pythons: str) -> str:
    """Launcher.bat: starts the launcher copy in the output folder with
    Python's windowless pythonw. It tries `pythons` first (launcher_pythons:
    setup.bat's own in work\\tools\\python is on no PATH), then the py
    launcher and pythonw on PATH, and says what to do when there is none
    instead of failing without a word."""
    lines = ["@echo off", "rem Starts the COD3 launcher (the setup tool's Play page).", 'cd /d "%~dp0"', 'set "PYW="']
    for python in pythons:
        quoted = python.replace("%", "%%")
        lines.append(f'if not defined PYW if exist "{quoted}" set PYW="{quoted}"')
    # [setup-layout] 2026-12-01 Each Python is tried by running it and reading errorlevel on its own line:
    # Wine's "where" finds everything and its "&&" runs after a missing command, which picked a pyw that
    # isn't there and then started nothing, without a word.
    lines += ['if not defined PYW pyw -3 -c "import tkinter" >nul 2>&1',
              "if not defined PYW if not errorlevel 1 set PYW=pyw -3",
              'if not defined PYW pythonw -c "import tkinter" >nul 2>&1',
              "if not defined PYW if not errorlevel 1 set PYW=pythonw",
              "if not defined PYW goto no_python",
              'start "" %PYW% "launcher\\cod3_waw_setup.py" --launcher',
              "exit /b",
              ":no_python",
              "echo Python 3 with Tkinter is needed for the launcher, and none was found.",
              "echo Install it from https://www.python.org/downloads/ (tick \"tcl/tk and IDLE\"), or run",
              "echo setup.bat in the project folder, which brings one. The game itself starts without it:",
              "echo bin\\cod3.exe (or bin-windows\\cod3.exe) in this folder.",
              "pause"]
    return "\r\n".join(lines) + "\r\n"


# The SDK (sdk.stamp.json) the generated code was last made with, in the
# project's generated/ folder (so deleting that folder forgets it too).
# [waw-decomp] 2026-11-16 Now the codegen tool's key (c3w/codegen_key.py), or the SDK stamp when there is no
# rexglue to take it from; the file name stays, so an older work folder translates once and is current after.
CODEGEN_SDK_STAMP = "c3w-codegen-sdk.json"


def same_bytes(a: Path, b: Path) -> bool:
    """[waw-decomp] 2026-11-16 Whether two files hold the same bytes (the sizes first, then the contents).

    The codegen translates the work tree's copy of each executable (default.xex, the level DLLs and
    codmp_xenonf.xex), and only the game folder's copy is checked against the known SHA-1s. A work-tree copy
    of the right size but other bytes was kept before and translated into the game (MP safety review
    rc2-mpsafe, route B1). Reading both costs about 0.1 s for the 16 files."""
    import filecmp
    return a.stat().st_size == b.stat().st_size and filecmp.cmp(a, b, shallow=False)


def _md5_file(path: Path) -> str:
    """[acct2-decomp] 2026-11-21: a file's MD5, as the discs' lists give them (c3w/disc_files.py)."""
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def codegen_sdk_changed(proj: Path, sdk_key: dict) -> bool:
    """Whether the generated code in `proj` was made with another SDK (or
    with one this tool didn't record)."""
    return read_json(Path(proj) / "generated" / CODEGEN_SDK_STAMP) != sdk_key


def forget_codegen(proj: Path) -> bool:
    """Removes the codegen's own up-to-date stamps (the build's
    generated/default/codegen.build.stamp and each module's codegen.stamp),
    so the next codegen run translates every module. The generated code
    itself stays. Returns whether there was anything to forget."""
    generated = Path(proj) / "generated"
    stamps = list(generated.glob("*/codegen.stamp")) + list(generated.glob("*/codegen.build.stamp"))
    for f in stamps:
        f.unlink(missing_ok=True)
    return bool(stamps)


def lf_patch(patch: Path, scratch: Path) -> Path:
    """`patch` itself, or a copy with LF line endings in `scratch` when every
    line of it ends in CRLF: a copy whose line endings an editor, a zip tool
    or a sync on Windows changed. git apply refuses that one, since the SDK's
    files end their lines with LF; none of the patches changes CRLF lines."""
    data = patch.read_bytes()
    lines = data.split(b"\n")[:-1]   # every line that has a line break after it
    if not lines or not all(line.endswith(b"\r") for line in lines):
        return patch
    scratch.mkdir(parents=True, exist_ok=True)
    copy = scratch / patch.name
    copy.write_bytes(data.replace(b"\r\n", b"\n"))
    return copy


def files_in_submodules(patch: Path) -> List[str]:
    """The files a patch changes inside the SDK's submodules (thirdparty/sdl3 and the like)."""
    folders = tuple(f"thirdparty/{name}/" for name in pinned_sources.SDK_PARTS)
    changed = re.findall(r"^diff --git a/(\S+) b/", patch.read_text(encoding="utf-8", errors="replace"), re.M)
    return [name for name in changed if name.startswith(folders)]


def patch_hash(patch: Path) -> str:
    """SHA-1 of a patch file as git applies it (LF line endings, as lf_patch
    makes them), so a copy whose line endings a Windows sync changed still
    counts as the same patch."""
    data = patch.read_bytes()
    lines = data.split(b"\n")[:-1]
    if lines and all(line.endswith(b"\r") for line in lines):
        data = data.replace(b"\r\n", b"\n")
    return hashlib.sha1(data).hexdigest()


def patch_files(patches_dir: Path, cross_windows: bool) -> List[Path]:
    """Every SDK patch file in the order git applies them: the main list, then
    (for the Windows SDK, on both systems) the ones in patches/mingw."""
    found = sorted(patches_dir.glob("*.patch"))
    if cross_windows:
        found += sorted((patches_dir / "mingw").glob("*.patch"))
    return found


def read_fork_file(patches_dir: Path) -> Optional[dict]:
    """patches/fork.json, checked: {"repo": a github.com URL, "commit": a full
    commit id, "base": the official commit it starts from, "shaders": the
    c3w/sdk_shaders.py version its resolve shaders were edited with,
    "patches": {patch file name relative to patches/: patch_hash}}. None when
    the file is missing or anything in it doesn't look right."""
    data = read_json(patches_dir / FORK_FILE)
    try:
        repo, commit, base = data["repo"], data["commit"], data["base"]
        shaders, held = data["shaders"], data["patches"]
    except (KeyError, TypeError):
        return None
    if not (isinstance(repo, str) and _GITHUB_REPO_URL.match(repo) and isinstance(commit, str)
            and _COMMIT_ID.match(commit) and isinstance(base, str) and _COMMIT_ID.match(base)
            and isinstance(shaders, str) and isinstance(held, dict)):
        return None
    for name, h in held.items():
        # Plain names inside patches/ only (the main list or mingw/).
        if not (isinstance(name, str) and isinstance(h, str) and re.fullmatch(r"(mingw/)?[A-Za-z0-9_.-]+\.patch", name)
                and re.fullmatch(r"[0-9a-f]{40}", h)):
            return None
    return data


@dataclass
class SdkSource:
    """Where an SDK checkout comes from. Both routes give the same tree, so
    `key` (what the built SDK depends on) is the same for both and switching
    route never rebuilds anything by itself."""
    official_patches: List[Path]          # applied on top of SDK_COMMIT
    key: dict
    fork_repo: Optional[str] = None
    fork_commit: Optional[str] = None
    fork_patches: List[Path] = field(default_factory=list)   # the files the fork commit doesn't hold yet
    fork_submodule_patches: List[Path] = field(default_factory=list)   # held, but for what they change in submodules
    why_not_fork: str = ""                # why only the official route is possible ("" if both are)


def plan_sdk_source(patches_dir: Path, cross_windows: bool, shaders_version: str) -> SdkSource:
    """Which commit an SDK checkout starts from and which patch files go on
    top, for the patch files as they are now."""
    patches = patch_files(patches_dir, cross_windows)
    hashes = {p: patch_hash(p) for p in patches}
    official_key = {"commit": SDK_COMMIT, "patches": [hashes[p] for p in patches]}
    fork = read_fork_file(patches_dir)
    why = ""
    if fork is None:
        why = f"no usable patches/{FORK_FILE}"
    elif fork["base"] != SDK_COMMIT:
        why = f"patches/{FORK_FILE} is for another official commit"
    elif fork["shaders"] != shaders_version:
        why = "c3w/sdk_shaders.py changed since that fork commit"
    else:
        for name, h in fork["patches"].items():
            p = patches_dir / name
            if not p.is_file():
                why = f"{name}, which that fork commit holds, is gone from patches/"
                break
            if patch_hash(p) != h:
                why = f"{name} changed since that fork commit"
                break
    if why:
        return SdkSource(official_patches=patches, key=official_key, why_not_fork=why)
    held = set(fork["patches"])
    newer = [p for p in patches if p.relative_to(patches_dir).as_posix() not in held]
    return SdkSource(official_patches=patches, fork_repo=fork["repo"], fork_commit=fork["commit"],
                     fork_patches=newer,
                     fork_submodule_patches=[p for p in patches if p not in newer and files_in_submodules(p)],
                     key={"fork": fork["commit"], "patches": [hashes[p] for p in newer]})


def missing_levels(build_dir: Path) -> List[str]:
    """Levels whose recompiled library (libcod3_<level>.so / cod3_<level>.dll)
    isn't in a build folder."""
    found = {p.name for p in build_dir.glob("*cod3_*.*") if p.suffix.lower() in (".so", ".dll")}
    return [lvl for lvl in LEVELS
            if not any(n.endswith(f"cod3_{lvl}.so") or n.endswith(f"cod3_{lvl}.dll") for n in found)]


def _same_device(a: Path, b: Path) -> bool:
    def existing(p: Path) -> Path:
        while not p.exists() and p.parent != p:
            p = p.parent
        return p
    try:
        return os.stat(existing(a)).st_dev == os.stat(existing(b)).st_dev
    except OSError:
        return False


def make_icon_png(size: int = 256) -> bytes:
    """A simple original icon (olive disc, white '3' bars, red dot) as PNG."""
    px = bytearray()
    c = size / 2
    for y in range(size):
        px.append(0)
        for x in range(size):
            dx, dy = x - c + 0.5, y - c + 0.5
            r = (dx * dx + dy * dy) ** 0.5
            rgba = (0, 0, 0, 0)
            if r < size * 0.48:
                rgba = (74, 83, 52, 255)
                if r > size * 0.44:
                    rgba = (40, 44, 28, 255)
                # a blocky "3": three horizontal bars joined on the right
                u, v = x / size, y / size
                bar = any(abs(v - yy) < 0.045 for yy in (0.30, 0.50, 0.70)) and 0.36 < u < 0.64
                stem = 0.56 < u < 0.64 and 0.255 < v < 0.745
                if bar or stem:
                    rgba = (235, 230, 215, 255)
                if (u - 0.70) ** 2 + (v - 0.30) ** 2 < 0.0012:
                    rgba = (200, 40, 30, 255)
            px.extend(rgba)

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes(px), 9)) + chunk(b"IEND", b""))
