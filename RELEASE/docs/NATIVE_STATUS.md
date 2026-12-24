# How native is each game?

Written 2026-12-22 for the owner's question: "how close are we to fully native for each game?" The tables per game are
kept by hand. The counts at the end come from a script ([How to renew this page](#how-to-renew-this-page)).

**Short answer:** no game is fully native yet, because in every game the game's own code is still machine-translated from
the console program. Leaving that apart, the two original Xbox games are closest, Call of Duty 3 is next, and Black Ops
is furthest away.

| Place | Game | Drawing | Sound | Films | What stands between it and fully native |
|---|---|---|---|---|---|
| 1 | Finest Hour, campaign | native | native | native | The translated game code. Its multiplayer is not started. |
| 1 | Big Red One, campaign and multiplayer | native | native | partly | The translated game code and the game's own film decoder. |
| 3 | Call of Duty 3, campaign and multiplayer | native | partly | native | The translated game code, the console system calls (files, pads, network, sound output) and the console memory layout. |
| 4 | World at War | partly | emulated | translated | It draws natively by default since 2026-12-23; particle effects, marks and sun shadows are still missing. Its sound decoder is still emulated. |
| 5 | Call of Duty 4, Call of Duty 2 | emulated | emulated | translated | Our native drawing exists but is unfinished and switched off, so the console's graphics chip is still emulated. |
| 6 | Call of Duty Classic | emulated | emulated | translated | Native drawing is only a design note. |
| 7 | Black Ops, campaign | emulated | emulated | translated | Native drawing was drafted outside the project and never landed. Fewest functions of our own (2). No multiplayer port. |

The order is a judgement from the tables below, not a measured score. There is no percentage on this page on purpose:
nobody has measured one.

## What the words mean

- **native**: PC code of ours, or a PC library, does the job.
- **partly**: some of it is native, the rest is translated or emulated. The row says which.
- **translated**: the console's own code, turned into C or C++ by a tool (ReXGlue for the Xbox 360, xboxrecomp for the
  original Xbox) and compiled for the PC. It runs directly on the PC's processor, but nobody wrote it by hand and it
  still works on the console's memory layout.
- **emulated**: PC code pretends to be a part of the console: its graphics chip, its sound decoder or its system calls.

Translated and emulated are different things. A game can have translated code and no emulated chip at all, as Finest Hour
and Big Red One do.

"SDK" below is ReXGlue, the toolkit that all Xbox 360 games here are built with. `P` is the project folder and `W` the
work folder on the main PC; proofs are kept in `W` and are not published.

## Call of Duty 3

| Part | Campaign | Multiplayer | Evidence | What is left |
|---|---|---|---|---|
| Game logic | translated | translated | Counts below: 638 functions have code of ours attached, and only 36 of those are replaced outright | Replace system by system |
| Drawing | native | native | `cod3_native_vulkan` is on (`recomp/src/game/ngl_side/01_settings_switches_1.inc`); the game's Direct3D runs without a graphics chip (`game/d3d_bypass.cpp`). [NATIVE_RENDERER.md](NATIVE_RENDERER.md) | Missing objects, guns with 3 players, speed in split screen |
| Sound | partly | partly | Our own mixing, resampling and reverb are on (`game/fmod_native.cpp`, `fmod_mix_native.cpp`, `fmod_resampler_native.cpp`). The rest of the FMOD library is translated; sound output and XMA decoding are the SDK's. [COD3_AUDIO.md](COD3_AUDIO.md) | A native sound output and XMA decoder in place of the SDK's |
| Films | native | native | FFmpeg is the only film player (`game/native_movies.cpp`) | Nothing known |
| Input | partly | partly | Mouse and keyboard are ours; pads go through the SDK's copy of the console's pad calls, because `cod3_native_input` is off (`game/native_input.cpp`) | Prove the native pad path and switch it on |
| Network | not used | partly | Real network sockets under the SDK's copy of the console's network calls. Three PCs hosted and joined each other on 2026-12-22 (`W/online-tests-1222`) | Our own network layer and server browser |
| Files and saves | emulated | emulated | The console's file and save calls are answered by the SDK, onto normal PC files. Own answers landed: 0 (counts below) | Own file and save calls (drafted in `W/native1201`, not landed) |
| Memory and byte order | partly | partly | The game's textures, meshes and part of its other data now live outside the console's 512 MB (`game/native_memory_shadow.cpp`, on), but still with console addresses and swapped bytes | Plain PC memory, one system at a time, materials and textures first |
| Exact math | partly | partly | Changes 1 to 3 landed on 2026-12-22 (SDK patches 0380 to 0382): the translated code and our own versions give the Xbox 360's bits. See [Exact math](#exact-math-and-what-the-consoles-confirmed) | Change 4: vector rounding up and down on processors from before 2008 |

## Big Red One

| Part | Campaign | Multiplayer | Evidence | What is left |
|---|---|---|---|---|
| Game logic | translated | translated | xboxrecomp turns the whole program into C ([bro/README.md](../bro/README.md)) | Replace system by system |
| Drawing | native | native | The game's graphics library is rewritten on Vulkan (`bro/src/ngl`, `ngl_vk`). All 168 graphics stand-ins were checked one by one on 12-08 (`W/results/waw-decomp-bro1/proof/NATIVE-RENDER.md`) | The clean-up of old stand-ins that nothing calls |
| Sound | native | native | The sound library is ours, out through SDL3 (`bro/src/audio`) | Nothing known |
| Films | partly | partly | Our code sets the pace and plays the sound, but the pictures come from the game's own translated decoder (`bro/src/ngl/ngl_movie.c`) | A PC film decoder, as Finest Hour has |
| Input | native | native | SDL3 pads, keyboard and mouse (`bro/src/input`) | Nothing known |
| Network | not used | native | Own sockets and encryption (`bro/src/runtime/bro_xnet.c`, `xplat/src/xnet_udp.c`). One match between a Windows build under Wine and a Linux build passed | More players, real Windows, the server browser |
| Files and saves | native | native | `bro/src/runtime/bro_xapi_files.c`; proof `W/results/waw-decomp-bro1/proof/NATIVE-LOG.md` | Nothing known |
| Memory and byte order | partly | partly | No byte swapping is needed (the Xbox was little-endian like a PC), but the game still lives in 64 MB at the console's addresses | Free the data from fixed addresses |
| Exact math | partly | partly | The Xbox's rounding is built into the translated code (`bro_guest_round.h`) | Square root and reciprocal estimates still use the PC's processor, and AMD and Intel differ there |

## Finest Hour

| Part | Campaign | Multiplayer | Evidence | What is left |
|---|---|---|---|---|
| Game logic | translated | not started | As Big Red One; the game's RenderWare engine is translated too ([fh/README.md](../fh/README.md)) | Replace system by system |
| Drawing | native | not started | The game's Direct3D calls are answered with Vulkan (`fh/src/fh_draw.c`, `fh_present.c`) | A rocket that blocks the view (being fixed) |
| Sound | native | not started | Own mixer (`fh/src/fh_sound.c`, `fh_sound_mix.c`). [DSOUND-CENSUS.md](../fh/docs/DSOUND-CENSUS.md): no sound call is left that single player needs | One open question about a volume setting, in the same page |
| Films | native | not started | FFmpeg (`fh/src/fh_movie.c`) | Nothing known |
| Input | native | not started | `fh/src/fh_pad.c`, `fh_mouse_look.c` | Nothing known |
| Network | not used | not started | Only a design exists | The whole multiplayer program |
| Files and saves | partly | not started | xboxrecomp's copy of the Xbox system calls, onto normal PC files | Own file and save calls, as Big Red One has |
| Memory and byte order | partly | not started | As Big Red One: no byte swapping, 64 MB at the console's addresses | Free the data from fixed addresses |
| Exact math | partly | not started | Checked with the x87 calculator, not with a console | The same estimates as in Big Red One |

## World at War, Call of Duty 4 and Call of Duty 2

The three stand at the same place, so they share one table. World at War's multiplayer is not started; the other two have
a multiplayer program that is built and plays over system link.

| Part | Campaign | Multiplayer (CoD4, CoD2) | Evidence | What is left |
|---|---|---|---|---|
| Game logic | translated | translated | 24 to 49 functions extended by our code, none replaced (counts below) | Replace system by system |
| Drawing | World at War partly; the others emulated | emulated | World at War draws natively by default since 2026-12-23 (`waw_native_vulkan`); `cod4_native_vulkan` and `cod2_native_vulkan` are off | World at War lacks particle effects, marks, water ripples and sun shadows; Call of Duty 4 lacks glow, water, shadows and effects; split-screen views. List: `W/results/waw-decomp-native-gaps/PLAN.md` (12-08, partly done since) |
| Sound | emulated | emulated | The game's mixer is translated; output and XMA decoding are the SDK's | Own sound output and decoder, shared with Call of Duty 3 |
| Films | translated | translated | The game's own Bink decoder runs. World at War's native renderer can draw the picture natively, but it is off | FFmpeg, as in Call of Duty 3 |
| Input | partly | partly | Mouse is ours (`inputkit`); pads go through the SDK | The native pad path |
| Network | not used | partly | Real sockets under the SDK's copy of the console's calls | Own network layer |
| Files and saves | emulated | emulated | Answered by the SDK | Own file and save calls |
| Memory and byte order | emulated | emulated | Console layout with swapped bytes; 410 to 431 MB taken at the start (`W/results/native-memory-1215`) | As Call of Duty 3 |
| Exact math | partly | partly | See below | Land changes 1 to 3 after Call of Duty 3 |

## Call of Duty Classic

| Part | Campaign | Multiplayer | Evidence | What is left |
|---|---|---|---|---|
| Game logic | translated | translated | 12 functions with our code (counts below) | Replace system by system |
| Drawing | emulated | emulated | No native drawing switch in the source | Everything; only a design note exists |
| Sound | emulated | emulated | Answered by the SDK | As above |
| Films | translated | translated | The game's own RoQ player (`recomp_codclassic/src/game/film_log.cpp` only measures it) | A PC film player |
| Input | partly | partly | Mouse is ours; pads go through the SDK | The native pad path |
| Network | not used | partly | Built; the Xbox LIVE and Leaderboards menus still end the game | Those menus, then a match |
| Files and saves | emulated | emulated | Answered by the SDK | Own file and save calls |
| Memory and byte order | emulated | emulated | Console layout with swapped bytes | As Call of Duty 3 |
| Exact math | partly | partly | See below | Land changes 1 to 3 |

## Black Ops

| Part | Campaign | Multiplayer | Evidence | What is left |
|---|---|---|---|---|
| Game logic | translated | not started | 2 functions with our code (counts below) | Replace system by system |
| Drawing | emulated | not started | No native drawing in the project; a draft drew one level (`W/results/bo1-render`) | Bring the draft up to date and land it |
| Sound | emulated | not started | Answered by the SDK | As above |
| Films | translated | not started | No film code of ours in `recomp_bo1/src` | FFmpeg |
| Input | partly | not started | Mouse is ours; pads go through the SDK | The native pad path |
| Network | not used | not started | - | The whole multiplayer program |
| Files and saves | emulated | not started | Answered by the SDK | Own file and save calls |
| Memory and byte order | emulated | not started | Console layout with swapped bytes; 427 MB taken at the start | As Call of Duty 3 |
| Exact math | partly | not started | See below | Land changes 1 to 3 |

## Exact math, and what the consoles confirmed

The oracles are real consoles that answer questions about their own math. How to use them is in `ORACLES.md`,
which isn't part of a release.
They confirm the math. They do not show that a game is native, or that it looks or plays right.

| Asked | Answer |
|---|---|
| Xbox 360: does the translation tool do each instruction right? | 15,402 cases, none wrong |
| Xbox 360: Call of Duty 3's own math functions, 18,324 cases | None wrong since the corrections of 2026-12-22; 1,356 were wrong before |
| Xbox 360: single instructions, 29,173 newer questions | None wrong with the corrections; 7,043 were wrong before (mostly rare inputs) |
| PlayStation 3, as a second check of the same instructions | Same bits as the Xbox 360 in 27,208 questions; 15,944 new questions and 28.8 million sweep cases also match our calculation |
| PlayStation 4, standing in for an older AMD PC | 7,800 of 7,800 answers equal the main PC |
| Original Xbox games | Neither console can answer for them. They are checked with a calculator that works as the Xbox's processor does |

**The corrections (changes 1 to 3) are in Call of Duty 3 since 2026-12-22**, played on Linux, under Wine and on a Windows 11 laptop. The other
Xbox 360 games get the exact translated code with their next SDK build; their own native versions still have to follow. Every new build
now asks the Xbox 360 by itself about the original functions that the changed code names (`dev/tools/console_answers`).

## The counts

"Taken over by our code" counts the hooks in the sources, so campaign and multiplayer of one game show the same number:
**replaced** means our code runs instead of the translated function, **native with check** means our code runs and can be
compared with the translated one, **extended** means ours runs around it. The split between the last two is an estimate
made per source file. "Answered by our own code" counts only system calls we answer in place of the SDK. For the original
Xbox games a **fixed answer** is often right, because the PC has nothing to do there. Big Red One's multiplayer is built
with the campaign's table. The 15 extra level files of Call of Duty 3 are not counted.

<!-- generated: start (a script writes this part, don't edit it by hand) -->
Counted 2026-12-24 02:12 UTC.

| Xbox 360 program | Translated functions | Taken over by our code (replaced / native with check / extended) | Console system calls used | Answered by our own code | Native drawing |
|---|---|---|---|---|---|
| Call of Duty 3, campaign | 19,160 | 687 (37 / 71 / 579) | 178 | 0 | on |
| Call of Duty 3, multiplayer | 23,162 | 687 (37 / 71 / 579) | 216 | 0 | on |
| World at War, campaign | 14,768 | 51 (1 / 0 / 50) | 232 | 0 | on |
| Call of Duty 4, campaign | 12,453 | 28 (0 / 0 / 28) | 168 | 0 | off |
| Call of Duty 4, multiplayer | 12,433 | 28 (0 / 0 / 28) | 193 | 0 | off |
| Call of Duty 2, campaign | 20,972 | 49 (0 / 0 / 49) | 283 | 0 | off |
| Call of Duty 2, multiplayer | 20,812 | 49 (0 / 0 / 49) | 322 | 0 | off |
| Black Ops, campaign | 19,152 | 3 (0 / 0 / 3) | 249 | 0 | none |
| Call of Duty Classic, campaign | 15,121 | 12 (9 / 0 / 3) | 259 | 0 | none |
| Call of Duty Classic, multiplayer | 14,566 | 12 (9 / 0 / 3) | 258 | 0 | none |

| Original Xbox program | Translated functions | Console functions answered by our code | Given a fixed answer | Answered, by group | Fixed, by group |
|---|---|---|---|---|---|
| Big Red One, campaign | 52,174 | 151 | 153 | directsound 39, files 26, input 11, frame 9, text 7, texture 7, math 6, online 6, script 6, frontend 5, saves 5, quad 4, pmove 3, view 3, hud 2, material 2, settings 2, turret 2, debug 1, direct3d 1, level 1, mesh 1, physics 1, startup 1 | direct3d 77, mesh 20, texture 17, directsound 13, frame 9, material 9, memory 3, settings 3, quad 1, text 1 |
| Big Red One, multiplayer | 19,523 | 151 | 153 | directsound 39, files 26, input 11, frame 9, text 7, texture 7, math 6, online 6, script 6, frontend 5, saves 5, quad 4, pmove 3, view 3, hud 2, material 2, settings 2, turret 2, debug 1, direct3d 1, level 1, mesh 1, physics 1, startup 1 | direct3d 77, mesh 20, texture 17, directsound 13, frame 9, material 9, memory 3, settings 3, quad 1, text 1 |
| Finest Hour, campaign | 14,351 | 149 | 621 | direct3d 97, directsound 30, bink 11, input 7, game 2, renderware 2 | directsound 426, direct3d 195 |
<!-- generated: end -->

## How to renew this page

Renew it in the same job whenever a part becomes native, a native switch changes its default, or a fix from the oracles
lands in a game: change that game's row by hand, then renew the counts (about half a minute, it only reads):

```
python3 -I -B dev/tools/native_status/native_status.py --project . --work WORK_FOLDER --write
```

`WORK_FOLDER` is the folder that holds `results/console-answers`. Where each game's translated code is looked for is in
`dev/tools/native_status/game_programs.py`; a program whose code is gone from there shows "not on this PC".
