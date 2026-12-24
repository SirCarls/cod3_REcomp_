# Portable: everything stays in the project folder

The owner, 2026-12-21: "Wanna make sure all of which this game installs and works within are portable. dependencies
and tools included. This should be the standard to keep the work and game folder clean and clear." Also: "double
check everything downloads to the correct spots too. This goes for where the tools places them", "consider mac-os
too", "Make sure each application and appimage we make have their game icons from the discs", and on
2026-12-22 about those icons: "the mp exes need it too."

This is the standard for every game and tool in the project. Call of Duty 3 and the setup tool were audited first
(2026-12-21); the other games follow the same rules and are checked against them when they are next touched.

## The rules

1. **Two folders hold everything.** The project folder (sources, `work/`, `work/tools/`) and the game folder
   (the output you chose). Nothing the build downloads, unpacks, caches or builds goes anywhere else.
2. **Folders move.** Copy or move either folder, to another drive or another PC, and it still works. Paths are stored
   relative to the folder they belong to, and found again from where the program is, never from where it was.
3. **Nothing that was already on the PC is changed.** A compiler, Rust or Python you had is used as it is: never
   updated, never given new parts, never made the default. What is missing is put in `work/tools/`.
4. **Nothing outside is deleted or moved.** Saves, settings and caches from earlier versions stay where they are and
   keep working.
5. **A download is whole or it is gone.** It comes from one of the places in `data/dependencies.json` (or from your own
   `input` folder, see [DOWNLOADS.md](DOWNLOADS.md)). It is saved under a temporary name, checked against its SHA-256,
   and only then given its real name. A download or unpack that stops (an error, Cancel, a closed window) leaves no
   half file that a later build could mistake for a good one.
6. **Spaces and other characters in folder names work**, on Linux and Windows.
7. **One class per job.** Path handling is `c3w/project_paths.py` (`ProjectPaths`, `BuildCaches`); new code uses it
   instead of building paths of its own.
8. **What can't be inside the folder is listed below**, with the reason. Nothing else is allowed outside.

## Where everything goes

| What | Where | Who puts it there |
|---|---|---|
| Downloaded tools (CMake, Ninja, 7-Zip, LLVM, llvm-mingw, appimagetool, waifu2x, xboxrecomp; on Windows also MinGit, glslang and innoextract) | `work/tools/<name>/` | `deps.fetch_portable`, `bro_windows.fetch` |
| The downloaded archives themselves | `work/tools/downloads/` | `common.download` |
| Rust, when the PC has none or it lacks what the build needs | `work/tools/rust/` | `pinned_rust.PinnedRust` |
| The ripper's Rust libraries, each at the version in `engine/Cargo.lock` | `work/tools/rust/crates/` | `pinned_crates.PinnedCrates` |
| Sources made from GitHub zips you put into `input` | `work/tools/own-sources/` | `source_zip.SourceZip` |
| What cargo itself keeps | `work/tools/rust/cargo/` (also when the PC's own Rust is used) | `BuildCaches` (`CARGO_HOME`) |
| ccache, sccache and pip caches | `work/tools/caches/` | `BuildCaches` |
| Windows only: what the compilers set down for a moment while a build runs | `work/tools/caches/temp/`, emptied when the build ends | `BuildCaches.during_build` |
| What cargo builds | `work/rust-target/` | `rippers.get_rip` |
| The SDK's source and its builds | `work/rexglue-sdk/` | `pipeline` |
| Each game's build folders | `work/<game>/` | `pipeline`, `x360_ports`, `bro`, `fh` |
| The setup tool's own settings, saved profiles and logs | `config/` in the project (`config/logs/` for the logs), paths stored relative to it | `common.config_dir`, `gui`, `profiles` |
| A packed disc's or map pack's unpacked copy | `work-unpacked/` beside the work folder (named after it), deleted when the job ends; what a crash left there goes at the next start | `my_games/unpacked_files.py` |
| The game: programs, game files, saves, settings, shader cache | the game folder (`bin/` or the AppImage, `assets/`, `userdata/`, `*.toml`, `cache/`) | the game itself |
| How the last build went, for whoever comes back to it later | `BUILD RESULT.txt` in the game folder (in `work/` until that folder exists) | `build_result.BuildResult` |
| Windows only: Python from `setup.bat`, a plain folder and not an installed one | `work/tools/python/` | `setup.bat` |
| Windows only: the Ubuntu system a Linux build is made in | `work/wsl/`, removed after the build; its download in `work/tools/downloads/` | `deps.fetch_wsl_image` |

A cache folder you set yourself before starting (`CARGO_HOME`, `CCACHE_DIR`, `SCCACHE_DIR`, `PIP_CACHE_DIR`) stays
your choice: it may hold what your builds need, such as a company mirror's settings.

## What is allowed outside, and why

| What | Where | Why it can't be inside |
|---|---|---|
| A short link to a folder whose path has spaces, or on Windows is long | Linux: `~/.cache/cod3-waw-setup/` (else `/var/tmp`); Windows: `c3w-*` in the nearest folder above the project that has a plain name, else in `%LOCALAPPDATA%`, else in the drive's root. The PC's own Python gets its link in `work/tools/` | Some build tools break on spaces. It is one link, not a copy; the files stay in the project. The tool removes its own links that point nowhere. |
| Linux build packages (compilers, development libraries) | The system, through your package manager | Only a package manager can install them. Listed and asked for first. |
| The WSL 2 feature, for a Linux build made on Windows | Windows itself | It is a part of Windows. The Linux system used with it is kept in `work/wsl/`. |
| The setup tool's settings, only when the project folder can't be written | `~/.config/cod3-waw-setup` or `%APPDATA%\cod3-waw-setup` | There is nowhere else to save them. Settings from before 2026-10-10 that are still there are copied into `config/` once and left in place. |
| An AppImage while the game runs | The system's temporary folder: one empty folder the image is mounted on | How AppImages start. Removed when the game closes. Where an image can't be mounted (no `fusermount`, or no `/dev/fuse` as in a container) nothing is put there: the image is unpacked once into `<image>.unpacked/` beside itself. The plain `bin/` folder choice needs neither. |
| The small script a package install runs as administrator | A private folder in the system's temporary folder, removed afterwards | It must not be writable by other users while it runs as administrator. |
| Linux: compiler and CMake test files | The system's temporary folder, removed by the tools | The tools' own behavior; a few kB for moments. On Windows they stay in `work/tools/caches/temp/`. |
| Windows' own notes about programs that ran | Windows itself (its Prefetch folder, Windows Security's history) | Windows keeps them about every program. |
| The graphics driver's shader cache | The driver's own folder (Linux: `~/.cache/nvidia/` or `~/.cache/mesa_shader_cache*/`; Windows: under `%LOCALAPPDATA%`) | The driver keeps one cache for every program on the PC, under its own size limit. The game's own cache is in the game folder. See also "Not covered". |
| Wine's own folder (its prefix), when a Windows build is tested on Linux | `$WINEPREFIX`, or `~/.wine` when that isn't set | Wine's own. Only developers' test runs use it. The project's test runner gives its runs a prefix on the work drive, never `~/.wine`. |
| The memory of an Xbox 360 game while it runs (Linux) | A shared-memory name, `/dev/shm/xenia_memory_<number>`, taken away again in the same moment it is made | It is the game's memory, not a file on a drive: the SDK lays the console's address space out over it. Nothing stays behind, because the name is removed again right after it is made. |
| A desktop message bus (D-Bus), only on a PC that runs none | One small file in `~/.dbus/session-bus/`, a socket name in the temporary folder, and the bus's helper program (`dbus-launch`), which keeps running after the game closes | The window library the games use (SDL) talks to the desktop over this bus, for example to keep the screen saver away. Where no bus runs, the system's D-Bus library starts one and notes it there; the games don't ask for that and can't choose the place. Every usual desktop already runs a bus, and then nothing is started or written. Seen in the project's test sandbox, which has none. |
| The keys that sign a release, only on the PC of whoever publishes the project | `~/.config/cod3-release-keys/` | They must never lie in a folder that is published (`docs/UPDATES.md`). |

Read only, never written: discs and downloads you point the tool at, and for World at War map packs your own
Downloads folder, where the tool looks for the patch files you downloaded.

## How to check a change

Read the code, then play it and look: the folder that Call of Duty 2 made beside itself (`shaders` in the fixes below)
was only found that way. Make an empty file before the run, play a level, and list what is newer:

```
touch before-run
find "<game folder>" "$HOME" /tmp /var/tmp -xdev -newer before-run -type f
```

In the game folder only its saves, logs and caches (`userdata/`, or `saves/` for the original Xbox games), its
settings file (`<game>.toml`) and, where an AppImage can't be mounted, `<image>.unpacked/` may appear. Outside it, only
what the table above names. Other programs write into the home folder too, so look at who owns a surprise.

## What the PC must already have

These can't be put in a folder: a graphics driver with Vulkan (and on Linux the Vulkan loader), the C library and
the desktop's own libraries on Linux, and on Windows the system DLLs every Windows has. `cod3_waw_setup.py doctor`
lists what is missing. On Windows nothing else is needed: a build there starts from a PC with nothing installed
(`docs/BUILDING_ON_WINDOWS.md`).

## The game window's icon comes from your disc

Every program the project makes shows the picture your own disc carries for the console's dashboard. Nothing is
shipped with the project.

| Where it shows | How |
|---|---|
| A Windows `.exe` (the file, its window, the taskbar) | The picture is written into the `.exe` as its icon (`packaging.PeIcon`) |
| An AppImage (the file, a menu entry) | `.DirIcon`, `<game>.png` and `<game>.desktop` inside the image |
| A Linux game window, taskbar and Alt+Tab | `window-icon.bmp` beside the programs, loaded when the window opens (`xplat/window_icon.h`; SDK patch 0368) |
| The launcher's window (`Launcher.sh`, `Launcher.bat`) and the setup tool's window | The picture in the game folder that is open in it (`cod3.png`); before anything is built there, the tool's own plain icon (`c3w/window_picture.py`) |
| A shortcut you make yourself | `<game>.png` and `<game>.ico` in the game folder |

Every program of a game gets the same picture, the multiplayer program as well as the campaign's (`cod3` and
`cod3mp`, `bro` and `bromp`, each program of an Xbox 360 port). The build's line "Icon set on ..." names the
`.exe` files that got it; one that couldn't take it is named in a warning.

Which picture: an Xbox 360 disc has one, its title picture. An original Xbox disc has two, both inside `default.xbe`:
the title picture (128x128, shown for the game) and the save picture (64x64, shown beside its saves). A game uses
its title picture unless its entry in `c3w/xbox_package.py` (`XboxGame.icon_pictures`) names another order. Big Red
One uses its save picture, the soldier's face, and its title picture only when a disc has no save picture: the
owner chose it on 2026-12-22, because the title picture is a plain red "1". Finest Hour uses its title picture.

When a disc has no picture that reads, the build says so as a warning and the setup tool's own plain icon is used;
no picture is drawn to look like the game's.

## What was wrong, and the fixes (2026-12-21 and 12-22)

| Problem | Root cause | Evidence | Fix |
|---|---|---|---|
| Settings and profiles broke when the project folder moved | The settings file and the profiles stored full paths | `config/settings.json` held full paths for folders inside the project | `ProjectPaths` stores paths inside the project relative to it and resolves them on load |
| cargo, pip, ccache and sccache wrote into the home folder | Nothing told them otherwise, so each used its default | The ripper's libraries were listed for `~/.cargo/registry` | `BuildCaches` points them into `work/tools/` for every program the build starts |
| The PC's own Rust could be changed | `install_rust` ran `rustup update` and `rustup default` on a Rust the user already had, and added the Windows target to it | The calls were in `deps.install_rust` and `rippers.build_windows_rip` | A Rust on the PC is only used. What it lacks is installed in `work/tools/rust` instead |
| A cancelled download could leave a half file | The `.part` file was removed on an error but not on Cancel | `common.download` returned before the removal | It is removed on every way out |
| A half-unpacked tool could look complete | Tools were unpacked straight into their final folder | `fetch_portable` unpacked in place | Unpacked beside it, checked, then moved into place |
| Dead links collected in the cache folder | A link for each moved or deleted project stayed | Links found pointing at folders that no longer exist | The tool removes its own links that point nowhere, and only those |
| The ripper build lost `PATH` | `get_rip` passed an empty environment when none was given | `rippers.get_rip` | It uses the current environment |
| No game window had an icon on Linux | A Linux program file can't carry an icon, and no game set one on its window | No call to set a window icon in any game or in the SDK | The packager writes `window-icon.bmp`; every game loads it |
| A missing disc picture was easy to miss | It was reported as an ordinary line | `title_png` in `pipeline.py` and `xbox_package.py` | Reported as a warning |
| An AppImage didn't start where FUSE has its helper but no device (a container, a sandbox) | The test for FUSE looked for the `fusermount` program only, and was written out four times | `packaging.fuse_env`, the Play page and both `play.sh` texts; the project's own test sandbox is such a place | One rule, `packaging.fuse_usable` and `FUSE_CHECK_SH`: the helper and `/dev/fuse`. Otherwise the AppImage is unpacked beside itself and started from there (two rows down) |
| On Windows, the Ubuntu for a Linux build could be announced in the wrong folder | `fetch_wsl_image` worked the folder out from the downloads folder (`work/tools/wsl`); it is kept in `work/wsl` | `deps.fetch_wsl_image` against `ensure_distro(self.work / "wsl", ...)` in `pipeline.py` | The function is given the real folder and names that one |
| A build that was stopped during the SDK's download broke the next one | A stopped git leaves its lock file and half-written files behind. The next build only warned about it and compiled an emptied header | `index.lock` and a 0-byte Vulkan header, both of the minute an earlier run was stopped; the error came 700 files later | `c3w/git_folder.py`: one copy of the tool at a time works in the SDK's folder, and removes such leftovers first. A part that still can't be put back is downloaded again, never built from |
| On Windows, a Python in `C:\Program Files` got a link in the root of `C:` | The link went to the nearest folder with a plain name above Python's own folder | Read from `alias_path` when the Windows 11 laptop's test was prepared | That link lies in the project's `work/tools/`. Checked by a unit test only: the laptop's build used the Python of `setup.bat` |
| Call of Duty 3's build could run its scripts with another Python than the setup tool's | CMake wasn't told which one, and on Windows it takes the newest the registry names | The Windows 11 laptop's build of 12-22 used a Python 3.14 from the user's folder | Every CMake call names the Python the setup tool runs on (`Pipeline._python_setting`), as Big Red One's and Finest Hour's already did |
| Every install of the SDK left an entry in the home folder | The SDK's install step registered itself in CMake's User Package Registry (`~/.cmake/packages/rexglue`; on Windows a value in the user's registry), and nothing ever removes an entry | 24 entries on the project PC, most of them for folders that were gone | SDK patch 0369: the registration is off unless asked for. The builds already named their SDK by its folder and told CMake not to read the registry, so nothing used the entries |
| Where an AppImage can't be mounted, every build left 36 MB and every start of the game 410 MB in the temporary folder | Told to unpack and run (`APPIMAGE_EXTRACT_AND_RUN`), an AppImage's runtime unpacks into the temporary folder at each start and leaves the copy there when the program ends | `/tmp/appimage_extracted_*` still there after a clean quit, and no delete in the game's system-call record | That switch is no longer used. `packaging.UnpackedAppImage` and the launcher scripts (`packaging.appimage_start_sh`) unpack the image once into `<image>.unpacked/` beside it, with a stamp of the image's size and time. A changed image is unpacked again; a build that writes a new image removes the copy |
| The build's "Icon set on ..." line could name the wrong programs | When one program couldn't take the icon, the line listed the first names of the list instead of the programs that got it | `_brand_windows` in `pipeline.py` and `xbox_package.py` | `packaging.brand_windows_programs` returns the programs that got the icon, and the line names those |
| Finest Hour built on a Windows PC had no films, unless Call of Duty 3 had been built in the same work folder | The films are decoded with FFmpeg, built from its source. The Windows build looked for that source only inside the SDK; without the SDK it left the films out, with one line in the log | `parts.ffmpeg` in `fh.py`'s Windows part | The source is fetched there like SDL3's and Dear ImGui's: the SDK's commit, asked for first, kept in `work/tools/bro-windows-src/` (`fh_windows.film_source`) |
| Three saved discs weren't found any more | A disc outside the project folder is saved with its full path, and the owner had moved the disc folder on its drive | `bro_source`, `fh_source` and `port_waw_source` in `config/settings.json` | The three paths were corrected on the project PC. The tool can't follow a folder that was moved somewhere else; see "Not covered" |
| The windows of the launcher and the setup tool had no icon | Nothing gave them one, so the desktop showed its picture for unknown programs, and Windows shows Python's | No call that sets a window icon anywhere in `c3w/` | `window_picture.WindowPicture` puts the picture from the game folder on every window of the program, at the start and again when a build ends. On Windows the program also names itself, so that the taskbar doesn't file it under Python |
| Big Red One and Finest Hour could be built with the PC's own SDL3, the library that gives them their window, sound and gamepads. Such a game lacks the project's fixes to SDL3 and starts only on a PC that has SDL3 installed | Given no SDL3, their CMake files took any that CMake could find, and the setup tool gave them none when the work folder had no SDK | `find_package(SDL3 CONFIG QUIET)` in `bro/CMakeLists.txt` and `fh/CMakeLists.txt`, `system_sdl3` in `c3w/bro.py` | The setup tool always makes the project's SDK first and passes its SDL3 (`c3w/borrowed_sdk.py`). Without it both builds stop and say what to pass (`xplat/cmake/XplatSdl3.cmake`). The other games are built on the SDK itself and never had the choice |
| Big Red One's Windows multiplayer program (`bromp.exe`) was no longer built, so there was no program to give the icon to | `bro/src/ngl/ngl_font.c` included `ngl_screen_item.h` only when the button-picture library (glyphkit) is part of the build, but calls two of its functions in every build, and multiplayer is built without glyphkit. The Linux compiler only warned about the undeclared calls; the Windows compiler stops at them | The build's own lines: `ngl_font.c:1262:5: error: call to undeclared function 'ngl_screen_item_begin'`, then "The Windows version wasn't made" | The include stands outside the glyphkit block. Multiplayer still builds without glyphkit; adding it there is separate work |
| Call of Duty 2's campaign, with the native renderer switched on (F2, off by default), made a folder `shaders` in the folder it was started from and wrote up to 14 MB of the game's data into it while playing | The files belong to a developers' check that saves eight single frames. When the renderer learned to draw every frame, this part of the check came to run on every frame too. The check's folder is only set while the check is on, so the path was a relative one | A one-minute run under Wine wrote 169 files into `bin-windows/shaders/` | `native_side.cpp`: the files are saved for the check's own frames only, and nothing is saved when the check has no folder |
| A build on a Windows PC installed things outside the project folder: Visual Studio's Build Tools, the Windows SDK, and Python through winget | The Windows version was made in two ways: on Linux with llvm-mingw, on Windows with Visual Studio's libraries, which only Microsoft's installer can put on a PC | `deps.install_vs_build_tools`, `setup.bat`; twelve logs of users' Windows builds, none of which reached a finished game | One way on both systems: llvm-mingw, the same version, as a download that is only unpacked (`game_kit.WindowsKit`, `sdk_builds.py`). `setup.bat` unpacks a Python that runs from any folder. No Visual Studio, no winget, no administrator rights |
| On Windows, everything the compilers set down for a moment went to the drive Windows is on | The programs took the temporary folder from the user's profile | `TEMP` and `TMP` were left as they were | `BuildCaches.during_build` gives a build a temporary folder of its own in `work/tools/caches/temp/` and empties it afterwards |
| The game's shortcut on Windows was made through PowerShell, which keeps caches in the user's profile, and held only the full path of the game | It was the quick way to make one | `pipeline.py`'s call of `powershell` | `windows_shortcut.py` uses Windows' own ShellLink object. The shortcut also holds the way from its own folder to the game |
| `Launcher.bat` stopped finding its Python when the project folder was moved | It held Python's full path | `launcher_bat(sys.executable)` | It looks first by the place seen from the game folder (`launcher_pythons`) |
| Every build downloaded 7-Zip and innoextract, also from a disc alone | They were wanted whatever was built | `deps.plan` | They come only when a build opens an installer or archive that Python can't |

## Not covered

- Settings saved before 2026-12-21 hold full paths. They still load on the same PC, and closing the setup tool once
  saves them the new way. A project that was moved before that happened needs its folders picked once more: the old
  file doesn't say where the project was, so guessing which paths were inside it would be a guess.
- A moved `work/` folder keeps its downloads, tools and stamps (they hold no full paths). CMake's build folders do
  hold full paths, as CMake's always do, so the first build after a move configures them again and compiles what
  CMake then considers changed.
- A running sccache server keeps the folder it started with until it is restarted.
- A cache folder set in a tool's own settings file instead of the environment (for example in `~/.cargo/config.toml`
  when `CARGO_HOME` isn't set) is not read; the project's folder is used.
- Wayland desktops that don't support window icons from programs show the icon only for an installed menu entry. The
  AppImage has the entry inside it; installing it is the desktop's or an AppImage helper's job.
- The developers' test scripts (`dev/tools/rea/`, `glyphkit/run/`) hold the project folder and the work folder of the
  PC they were written for, as defaults that `COD3_PROJECT` and `REA_WORK` replace. They are tools for the project's
  own test PC. The release check (`tools/check_release.py`) reports a published file that names that PC's folders as
  an error.
- A disc, a game install or an output folder kept outside the project folder is saved with its full path. When you
  move or rename it, the build names what isn't there ("... isn't there.") and you pick it again. The tool never
  searches a drive for it.
- On a PC that can't mount AppImages, the first start after a build takes longer, because the image is unpacked
  first. Two first starts at the same moment were not tried; each unpacks into a folder of its own and the first
  to finish is the one used.
- A PC that couldn't mount AppImages and later can keeps `<image>.unpacked/` until the next build writes a new
  image. It isn't used any more and can be deleted.
- Started by itself (a double click on the `.AppImage`) on a PC that can't mount it, the image shows the AppImage
  runtime's own message about FUSE. Start the game with its launcher script, which does the unpacking.
- On Linux a graphics driver can be told to keep its shader cache in another folder (NVIDIA:
  `__GL_SHADER_DISK_CACHE_PATH`; Mesa, for AMD and Intel: `MESA_SHADER_CACHE_DIR`). The games don't set these. If you
  want that cache in the game folder too, set them before you start the game.
- The project's test sandbox has no network, so no download was run for real there. The download code is covered by
  its tests and by builds from archives that were already in `work/tools/downloads/` and passed the SHA-256 check.
- Of the Xbox 360 ports the setup tool compiled Call of Duty 2 in this audit, not Call of Duty 4 and World at War;
  see "Checked" below.
- A `shaders` folder that an earlier Call of Duty 2 left behind is not removed. No game reads it; it can be deleted.

## macOS (designed for, not built, NOT TESTED: the project has no Mac)

Nothing here has run on a Mac. This is what a macOS build needs, so new code doesn't close the door on it.

- **The app bundle.** A game is `Name.app` with the program in `Contents/MacOS/` and read-only files in
  `Contents/Resources/`. A signed bundle must never be written into: saves, settings and caches can't sit beside the
  program as they do on Linux and Windows. They go in a folder next to the `.app` (portable), and when that folder
  can't be written, in `~/Library/Application Support/<game>/`. `ProjectPaths` is where that choice belongs.
- **Path randomization.** Since macOS 10.12 an app started from a read-only disk image is copied to a random place
  first (Apple: "Gatekeeper path randomization"), which breaks every path from the program to files outside its
  bundle. Developers report the same for a downloaded app that was never moved in Finder; that was not checked here.
  "The folder the program is in" is then useless for finding game files or saves. The app has to notice it (its
  path is under `/private/var/folders/.../AppTranslocation/`) and ask to be moved, or ask where the game folder is.
- **Disk names ignore case by default.** Two files whose names differ only in capitals are one file. The game files
  and the tools' output must not rely on that difference, and look-ups must not rely on it being ignored either,
  because Linux does tell them apart.
- **Two kinds of Mac.** Every download needs an Intel (x86_64) and an Apple silicon (arm64) entry with its own
  SHA-256, or one universal file. The recompiled game code is built for x86_64 only today; Apple silicon needs an
  arm64 build of it, or Rosetta 2, which Apple is ending: macOS 27 is its last
  release for Intel-only apps, apart from a part kept for older games (Apple's notice, read 2026-12-21).
- **Vulkan.** macOS has no Vulkan of its own. The renderer needs MoltenVK (Vulkan on Metal) inside the bundle, and
  every Vulkan feature the renderer uses checked against what MoltenVK offers. The SDK already has Mac window code
  (`surface_mac.cpp`).
- **The icon.** A `.icns` file in `Contents/Resources/`, made from the same disc picture at build time.
- **The setup tool.** `common.py` knows Windows and Linux only. It needs a macOS branch, the Mac builds of the
  programs (their files are in `data/dependencies.json` already, compared with their checksums but never run), Xcode's
  command line tools as the system requirement, and `hdiutil` or
  the existing reader for disc images.
- **Running unsigned.** Without an Apple developer signature, macOS refuses to start a downloaded app until the user
  allows it in System Settings. A build made on the user's own Mac doesn't have that problem.

## Checked

Everything below ran on the project's Linux PC on 2026-12-21 and 12-22. "Under Wine" means the Windows `.exe`, run
with Wine on that PC. The test sandbox there has no network, can't mount an AppImage and runs no desktop message bus.
The campaign runs loaded a level and played in it. The runs of the multiplayer programs stayed in their own menus: they
show the window icon and a clean start and end, not a played match. No window took the keyboard from the desktop; in
three of the runs under Wine that wasn't checked.

**The setup tool's own tests.** 1,140 run, none fails, 6 are left out on this PC (`python3 -B -m unittest discover -s
COD_3_WAW_Setup-tool/tests`, run from the project folder).

**Call of Duty 3, built whole by the setup tool** (`build --linux --windows`, the AppImage choice), from a copy of the
project whose path has spaces, into a game folder whose name has a space:

- First build: exit code 0. The game was played from that folder. Then the folder was moved and renamed, and the
  game was played from the new place on Linux (the AppImage) and under Wine (`cod3.exe`). All three runs reached the
  level and quit by themselves, the two from the new place with exit code 0 (the first run's code wasn't written
  down), and the game's log names the moved folder for its saves and settings.
- That build is what showed the leftovers in the table of fixes: two new entries in CMake's registry and the
  unpacked AppImage copies in the temporary folder.
- Second build, with the fixes: exit code 0 after 31 minutes. CMake's registry held the same 22 entries before and
  after. Nothing unpacked was left in the temporary folder; the packing tool was unpacked once, beside itself (36 MB).
- `cod3.exe` and `cod3mp.exe` each hold the disc's picture at all six sizes, byte for byte the pictures made from the
  disc. The AppImage's own icon is that picture, its desktop entry names it, and the `window-icon.bmp` inside it is
  the picture pixel for pixel.
- The first start of that build was recorded system call by system call. The game wrote into its own folder
  (`userdata/`, `cod3.toml`, and the unpacked copy of the AppImage, 410 MB, made once and used again by every later
  start) and, outside it, only into the graphics driver's cache. Its window's icon was the disc's picture: 0 of
  4,096 pixels differ.
- The second build was played at the five frame-rate settings in the campaign's Saint-Lô level, on Linux through its
  launcher and under Wine. Every run quit normally with exit code 0. The middle value of the frame rates the game
  wrote while playing (the PC was running other tests and builds at the same time, so the two fastest settings show
  what it reached then):

  | | 20 | 30 | 60 | 144 | no limit |
  |---|---|---|---|---|---|
  | Call of Duty 3, Linux | 20.0 | 30.0 | 60.0 | 143.8 | 115.7 |
  | Call of Duty 3, Wine | 20.0 | 30.0 | 60.0 | 143.7 | 98.6 |

- Window icons: on Linux the window's 64x64 icon is the disc's picture pixel for pixel in each of these runs. Under
  Wine the window's 32x32 and 16x16 icons are that picture at those sizes, pixel for pixel, in each of them too.
- The multiplayer program shows the same picture: `cod3mp` on Linux (64x64) and `cod3mp.exe` under Wine (32x32 and
  16x16), 0 pixels differ. Both were started to their menu and quit with exit code 0.

**Big Red One and Finest Hour** (`bro build` and `fh build`, each with `--windows`), from the owner's discs:

- Both builds: exit code 0. Big Red One's `bro.png` is its disc's save picture byte for byte, and Finest Hour's
  `fh.png` its disc's title picture. `bro.exe`, `bromp.exe` and `fh.exe` each hold their game's picture at all six
  sizes; Big Red One's AppImage holds `bro` and `bromp`, and its own icon and the `window-icon.bmp` inside it are
  that picture.
- Each game was played at the five frame-rate settings, on Linux and under Wine: 150 seconds a run for Big Red One,
  105 for Finest Hour. No log has a crash line. The last frame rate each run wrote (the PC was running other tests
  and builds at the same time, so the two fastest settings show what it reached then):

  | | 20 | 30 | 60 | 144 | no limit |
  |---|---|---|---|---|---|
  | Big Red One, Linux | 20.0 | 30.0 | 60.0 | 144.1 | 189.4 |
  | Big Red One, Wine | 20.0 | 30.0 | 60.0 | 144.0 | 246.0 |
  | Finest Hour, Linux | 20.0 | 30.0 | 59.7 | 133.4 | 112.1 |
  | Finest Hour, Wine | 20.0 | 30.0 | none written | 138.8 | 113.2 |

  Finest Hour's 60 run under Wine wrote no frame-rate line; its pictures show the level being played to the end of
  the run.
- Window icons: on Linux each window's icon is the game's picture pixel for pixel (64x64 for Big Red One, 128x128 for
  Finest Hour). Under Wine the window's 32x32 and 16x16 icons are that picture at those sizes, pixel for pixel.
- One Linux run of each game was recorded system call by system call, with a saves folder that the test chose. Neither
  wrote anything else in its game folder. Outside it, both wrote into the graphics driver's cache, and Big Red One's
  run started the message bus described under "What is allowed outside". Started with `play.sh`, the only files Finest
  Hour changed in its game folder were its saves (`saves/`).
- Big Red One's multiplayer program on Linux (`bromp`): 60 seconds in its menus at 60.0 frames a second, no crash
  line, its window's icon the same picture. Under Wine (`bromp.exe`): the same, at 60.0, and the window's 32x32 and
  16x16 icons are that picture pixel for pixel.
- Packed as AppImages and started with their launcher scripts, where no image can be mounted: Finest Hour played 105
  seconds, 59.7 frames a second at the setting 60; the image was unpacked once beside itself (33 MB), nothing was left
  in the temporary folder, and the window's 128x128 icon is the disc's picture. Big Red One
  played 150 seconds at 60.0; its image was unpacked once (103 MB), nothing was left in the temporary folder, only its
  saves changed in the game folder, and the window's 64x64 icon is the save picture.
- The SDK's SDL3 (the last change of 2026-12-21): both games were built by the setup tool with the old CMake files and
  with the new ones, for Linux and Windows. The configure step names the SDK's `libSDL3.a` for Linux, and no program
  asks the PC for an SDL3. `bro.exe`, `bromp.exe` and `fh.exe` are the same bytes as before; `bro`, `bromp` and `fh`
  hold the same functions and variables at the same sizes, linked in another order. With the SDK's finished files taken
  away, the setup tool made them again (two and a half minutes on the project PC, without internet) and its SDL3 came
  out the same bytes. With an empty work folder and no internet, both builds stopped after two seconds and said that the
  SDK couldn't be made and why. Configured by hand without an SDL3, both stop with the message that says what to pass.
  A new SDK patch reaches both games with their next build: a work folder whose SDK was older than patch 0372 (Linux
  sound) was brought up to date by itself, in three minutes, and the patched code is in `fh`, `bro` and `bromp`.
  Played once each on Linux at the setting 60: Finest Hour 59.6, Big Red One 60.0.
- Finest Hour's films without the SDK (2026-12-22): on a cloud machine with internet the setup tool's own step fetched
  FFmpeg's source from GitHub (5 seconds, 105 MB unpacked) and found it again on the next look. On the project's PC
  `fh.exe` was built with the fetched copy and with the SDK's; both have the film decoder. The two copies differ in
  two files only (`config.h`, which patch 0335 changes, and `config_film.h`), and `fh.exe` is built from neither. Built
  in the same folder and with the linker's clock held still (it writes the time of the build into every `.exe`), the
  two are the same file, byte for byte.

**Call of Duty 2, built by the setup tool** for Linux and Windows, with the native renderer switched on:

- The campaign was played in Moscow on Linux and under Wine. Before the fix one minute under Wine left 169 files in
  `bin-windows/shaders/`. With the fix a run of all five frame-rate settings wrote two to four files, all in
  `userdata/`, and nothing else in the game folder.
- The developers' check itself still works: its folder got the 160 shader files, their list, 10 lightmaps and its 16
  pictures, on both systems, and nothing was written beside it.
- The multiplayer program on Linux: a map loaded and played at 60 frames a second, nothing written outside `userdata/`.
- The native renderer reaches 20 to 30 frames a second in Moscow on the project PC while other tests run, so the
  settings 60, 144 and no limit show what it reached then, not the limit:

  | | 20 | 30 | 60 | 144 | no limit |
  |---|---|---|---|---|---|
  | Call of Duty 2, Linux | 19.9 | 24.5 | 28.4 | 29.1 | 19.7 |
  | Call of Duty 2, Wine | 20.0 | 28.2 | 26.8 | 23.2 | 24.5 |

**The launcher and the setup tool.** On a Linux test display (not the desktop) the launcher's window and its tooltip
carry the disc's picture, and the setup tool's window the tool's own icon, each at 64x64, 48x48, 32x32 and 16x16,
pixel for pixel. The Windows part was only read, not run.

**The windows of the other games.** Call of Duty 2, Call of Duty 4, World at War, Black Ops and Call of Duty Classic
were each started on Linux and under Wine from a folder of their own. On Linux the window's 64x64 icon is the picture
from the game's disc, pixel for pixel; under Wine the 32x32 and 16x16 icons are that picture at those sizes, pixel for
pixel. The same holds for the multiplayer programs of Call of Duty 2 and Call of Duty 4 on both; Call of Duty 2's
didn't quit in time under Wine and was closed (cause not known yet). Each run changed only `userdata/` (and the
AppImage's unpacked copy) in its game folder, apart from the Call of Duty 2 folder above, and outside it only the
graphics driver's cache.

**Call of Duty 3 on Windows 11, and again on Linux, with one compiler for every Windows program** (12-22):

- Windows 11 laptop, started with `setup.bat build --no-waw --yes`: exit code 0 after 16 minutes, downloads included.
  Outside the project folder nothing changed in the places that were compared: Windows' list of programs, the user's
  PATH and the root of `C:`. A second build, with the laptop's own tools hidden, downloaded all of its own and also took
  16 minutes. It was played there, campaign and a match. More in [BUILDING_ON_WINDOWS.md](BUILDING_ON_WINDOWS.md).
- The Linux PC, for Linux and Windows in one go: exit code 0 after 47 minutes, both systems' SDK included. The Linux
  version (as a plain folder, not an AppImage) was played in a level at the limits 20, 30, 60 and 144 and with no limit,
  the `.exe` under Wine at 60. Both multiplayer programs were started to their menu.
- The game refuses a disc program that isn't the one it was built from: it stops before the window opens, says so, and
  ends with exit code 6. (Tried with one changed byte, the campaign program on Linux, on Windows 11 and under Wine.)

**The pictures inside the files.** Each of these games has its own title picture (64x64) in its program on the disc,
and the campaign and multiplayer programs that were read (Call of Duty 2, Call of Duty 3, Call of Duty Classic) hold
the same one. The `.exe` files of Call of Duty 2, Call of Duty 4, World at War and Call of Duty Classic hold it at all
six sizes, byte for byte, and the AppImages of Call of Duty 2, Call of Duty 4 and World at War carry it too.

**Not run.**

- Call of Duty 4 and World at War were not rebuilt; programs from earlier builds were used for the checks above. The
  packaging class and the SDK patches are the ones Call of Duty 3's build used here.
- Call of Duty Classic is not built by the setup tool yet, and Black Ops, which is in its list since 12-22, has not been
  built with it. Their programs were given the picture by hand with the build's own code.
- On the Linux PC no download ran apart from FFmpeg's source, because its sandbox has no network. An archive that was
  already in `work/tools/downloads/` was checked against its SHA-256 and used.
- Nothing ran on macOS.
