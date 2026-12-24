# The Vulkan call check

Do two versions of the renderer make the same Vulkan calls, in the same order, with the same data? If they do, they
draw the same pictures and answer the same, so a change to the renderer's inside is proven without playing a game. It
needs no graphics card (a software Vulkan driver will do) and takes about five minutes on four processor cores.
What the two print and the messages they write are compared as well.

## How it works

The renderer finds every Vulkan function at run time, in the system's loader `libvulkan.so.1`. This folder builds a
loader of that name which passes every call on and writes it down first. A program is traced by putting the loader's
folder in `LD_LIBRARY_PATH`; neither the program nor the renderer is changed.

A call is one line of text: its name, every parameter, and what the parameters point at, structure by structure.
Handles are written as numbers in the order they were made, so the text does not depend on where the driver put things.
A `vkDestroy...` or `vkFreeMemory` call that is handed no object is left out: Vulkan does nothing for it, and a class
that knows it has nothing to destroy need not make it.
The trace is cut into pieces, one for each batch handed to the GPU, and a piece's hash covers the text of its calls and
the contents of all memory the program wrote for the GPU to read. The calls of a differing piece are written out in full.

Three kinds of programs are traced:

- **`every_start`** starts the renderer in one of the ways the games do and draws a few frames: `own`,
  `own_with_everything`, `own_twice`, `window`, `window_without_surface`, `borrowed`.
- **`made_up_game`** plays a made-up game: settings, textures, meshes, materials, lights, shadows, grass, effects,
  probes and size changes, chosen by a random number generator that gives the same game for the same start number. It
  also asks for things the renderer has to refuse (an unknown format, a texture that is not there). Two things can go
  wrong in a game, so that the renderer's ways out are compared too: a driver that refuses every Nth request for
  memory or a new object, from the start or once the game runs (`--refuse N[:FIRST]`), and a window that is resized,
  minimized, moved to another display or lost all the time (`--window N`). With `scaled` after the cache folder, the size the 3D scene
  is drawn at changes too (`ngl_vk_set_scene_scale`). The 38 games `compare_versions.py` plays
  reach 90 % of the renderer's lines (measured with gcov on 2026-12-22; Big Red One's recording and the starts
  alone: 54 %).
- **A recorded game**: the frame replay check's player (`../frame_replay`) with a recording.

## Use

    export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json          (one driver only, here Mesa's software one)
    python3 compare_versions.py <the ngl_vk folder before> <the one after> <a work folder> --recording big_red_one.rec

builds the programs with both versions, runs them all, and writes `SUMMARY.txt` in the work folder; the calls of what
differs are beside it. Call of Duty 3's recording needs its build's define: `--recording cod3.rec:NGL_VK_GRASS_SIZED`.
A change that is meant to make fewer or more of one call names it: `--allowed vkGetPhysicalDeviceFeatures`. `--only
made_up_game_14` runs again only what has that in its name.

`compare_calls.py` is the comparison of one program with itself: two builds of it, or the same one twice.

    cmake -S ngl_vk/tests/vulkan_call_trace -B build && cmake --build build
    ctest --test-dir build

runs the check's own tests: each kind of program makes the same calls twice, and one corner moved by one pixel is
noticed.

## Files

| File | What it is |
| --- | --- |
| `make_traced_calls.py` | writes the traced version of each function in `src/ngl_vk_functions.h`, from Vulkan's registry `vk.xml` |
| `tracing_loader.cpp` | the loader: the functions it gives out, and what a few calls need besides being written down |
| `call_trace.h` | `CallTrace`: calls as text, handles as numbers, the pieces and their hashes |
| `made_up_window.h` | `MadeUpWindow`: the answers of a window that changes all the time |
| `mapped_memory.h` | `MappedMemory`: the memory the program writes and the GPU reads |
| `render_pass_clears.h` | `RenderPassClears`: which part of a clear value a render pass uses |
| `every_start.cpp` | the program that starts the renderer in every way |
| `made_up_game.cpp` | the program that plays a made-up game |
| `made_up_things.h`, `made_up_draws.h` | its textures and meshes, and its mesh draws |
| `random_numbers.h` | `RandomNumbers`: the same numbers for the same start number |
| `renderer_host.h` | what a game gives the renderer, for both programs: a window surface, or a device to borrow |
| `compare_calls.py` | runs two builds of a program and compares what they did |
| `compare_versions.py` | the whole check for two versions of the renderer |

## What it does not show

- What the GPU makes of the calls: that is the same for the same calls, on the same card and driver.
- Speed.
- The Windows build. It is the same source; its own proof is that the games play under Wine.
- Parts no program here reaches: what a lost device sets off, multisampled targets too large for the GPU's memory, and
  a few failures in the middle of a start. `result.txt` of a replay lists the interface calls the recording never made.
- Memory the GPU writes (read-back buffers): the trace names it, the frame hashes in the program's output cover it.
  Made-up games and recordings are not drawn, so there the calls are the whole proof.
- Timing. A question whether the GPU is done is answered by count (every third one "not yet"), or it would depend on the
  speed of the machine.
