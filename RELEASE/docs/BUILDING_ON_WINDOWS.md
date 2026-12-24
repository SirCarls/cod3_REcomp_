# Building on Windows

How the setup tool builds the games on a Windows PC, what it downloads (always after you approve the list) and where that goes, and what to do when a build stops. The short version: extract the download to a short folder outside OneDrive, double-click `setup.bat`, approve the lists, and press **Build**.

**Nothing is installed.** The PC needs nothing but Windows: no Visual Studio, no Python, no administrator rights. Everything is downloaded into this folder and used from there, and deleting the folder removes it. The Windows programs are made with the same compiler (llvm-mingw), the same version of it and the same steps as when they are made on Linux.

## What you need

| | |
|---|---|
| **Windows** | 64-bit Windows 10 (22H2) or 11 on an x86-64 (Intel or AMD) PC. Windows on ARM runs the tools and the game through its x64 emulation; that hasn't been tested. |
| **Disk** | About 25 GB free for Call of Duty 3: 8 GB in the work folder while building (the SDK and the compiled game), about 12 GB for the output folder (the game, its files from your disc, the rips) and 2.5 GB for the downloaded tools in `work\tools`. All of it is in the project folder, on whichever drive that is. |
| **Memory** | 8 GB or more. Each build thread takes about 2 GB; the tool picks the number for you. |
| **Rights** | A normal user account. Nothing asks for administrator approval. |
| **Internet** | For the downloads below (about 2 GB the first time). Everything is kept for the next build. |
| **Your discs** | The disc image (`.iso`) of the game you want to build. |

**Where to put the project folder.** Extract the whole zip first (right-click, **Extract All**): starting `setup.bat` from inside the zip in File Explorer copies only that one file. Then put the folder at a short, plain path that OneDrive doesn't sync, for example `C:\Games\COD3`.

- **OneDrive** (Desktop, Documents and Pictures are often synced) uploads every file the build writes and locks files while it does, which makes builds fail with "Access is denied". "Check this PC" warns about it.
- **Spaces, long paths and letters like é or ж** in the folder's path are handled: the build reaches its folders through short links (directory junctions named `c3w-...`, which need no admin rights) in the nearest folder above that has a plain name, or else in your `AppData\Local`. Git is told to allow long paths. The files stay in the project folder. When the project folder's path has at most 40 characters, all of them plain, no link is made.

## The one-click path

1. **`setup.bat`** looks for a 64-bit Python 3.9 or newer with Tkinter (the window): first its own in `work\tools\python`, then the `py` launcher, then `python` on PATH. Without one it asks, downloads Python 3.12 (22 MB), checks the file and unpacks it into `work\tools\python`.
2. The setup tool's window opens. Pick your disc image and press **Build**. (Discs you put into the `input` folder are found by themselves.)
3. **The approval list** shows everything the build will download, where each one comes from and the folder it goes into. Nothing is downloaded before you approve. If you say no, nothing changes.
4. **Tools**: the downloads unpack into `work\tools`. The log shows what was found, with versions and paths.
5. **The SDK** ([ReXGlue](https://github.com/rexglue/rexglue-sdk)) is fetched with Git at a pinned commit with its submodules (about 1.5 GB), patched (`COD_3_WAW_Setup-tool\patches`) and built with llvm-mingw.
6. **The game's code** is translated from the disc's PowerPC code to C++ and compiled: the long part, 20-90 minutes.
7. **Packaging**: `bin\cod3.exe` with every DLL it needs, a shortcut and `Launcher.bat` in the output folder.

A build that stops or is canceled continues where it stopped when you press **Build** again.

## From a Command Prompt, with nobody watching

`--yes` approves every download, so nothing asks and nothing waits for a key, `setup.bat`'s own Python included. The disc of Call of Duty 3 is taken from the `input` folder:

```
setup.bat build --no-waw --yes
```

The other games are given their disc (an image or a folder with its files):

```
setup.bat cod2 build "input\Call of Duty 2.iso" --yes
setup.bat waw  build "input\Call of Duty World at War.iso" --yes
setup.bat cod4 build "input\Call of Duty 4.iso" --yes
setup.bat bo1  build "input\Call of Duty Black Ops.iso" --yes
setup.bat bro  build "input\Call of Duty 2 Big Red One.iso" --yes
setup.bat fh   build "input\Call of Duty Finest Hour.iso" --yes
```

- **The result** is a number, 0 when the build went through and 1 when it didn't (`echo %ERRORLEVEL%`), and a file, `BUILD RESULT.txt`, in the game's output folder. While the build runs it names the step it is at; afterwards it says whether the game was built, what went wrong if it wasn't, the programs that were made with their SHA-256, and which log tells more. Your user name and folders are taken out of it.
- **More than one game:** add `--keep-sdk` to Call of Duty 3 and the Xbox 360 games. The SDK then stays in the work folder (1.3 GB) and the next game uses it, instead of building it again.
- `setup.bat doctor` only looks: it lists the tools, their versions and what is missing.

## What each approval downloads, and where it goes

Each tool is a pinned release, checked against its SHA-256 before use (`c3w/deps.py`; sources in [SOURCES.md](SOURCES.md)). Downloads are kept in `work\tools\downloads`; `work\tools` survives the cleanup, so the next build needs none of them again. A tool that the PC already has and that is new enough is used where it is, and never changed.

| What | Only when | From | Goes into |
|---|---|---|---|
| Python 3.12 (asked by `setup.bat`), 22 MB | no usable Python | github.com/astral-sh | `work\tools\python` |
| llvm-mingw 20260908: the C++ compiler with the Windows headers and libraries, 191 MB | always: this version makes every Windows program | github.com/mstorsjo | `work\tools\llvm-mingw-win` (0.7 GB) |
| CMake 3.31.6, 46 MB, and Ninja 1.12.1 | missing or too old | github.com | `work\tools\cmake-win`, `work\tools\ninja-win` |
| MinGit 2.48.1 (Git for Windows' portable version), 47 MB | no Git, or one older than 2.31 | github.com/git-for-windows | `work\tools\git-win` |
| glslang 16.6.0: the shader compiler, 14 MB | no `glslc` on the PC | github.com/KhronosGroup | `work\tools\bro-glslang-win` |
| Rust 1.92.0 (rustup, minimal), about 200 MB | no prebuilt ripper (a release download has `engine\bin\win-amd64\rip.exe`, then no Rust is needed) | static.rust-lang.org | `work\tools\rust` (0.8 GB) |
| The ripper's two Rust libraries | Rust builds the ripper | crates.io | `work\tools\rust\cargo\registry` |
| ReXGlue SDK source with its submodules | first build | github.com | `work\rexglue-sdk` |
| 7-Zip 24.09 (`7zr.exe`, then the full 7-Zip unpacked from its installer) and innoextract 1.9 (optional) | World at War content from a PC disc or map pack downloads, and no 7-Zip on the PC | github.com/ip7z, github.com/dscharrer | `work\tools\7zr-win`, `work\tools\7zip-win`, `work\tools\innoextract-win` |
| waifu2x-ncnn-vulkan (optional texture upscaling) | the Textures option is on | github.com/nihui | `work\tools\waifu2x-win` |
| Ubuntu 24.04 for WSL | only when the Linux version is built too | releases.ubuntu.com | `work\wsl`, removed after the build |

Rust: the kind that brings its own linker (`x86_64-pc-windows-gnu`). A Rust you installed yourself is used as it is when it is of that kind; Rust's usual kind for Windows needs Visual Studio's linker, so then the build gets its own Rust.

**What is left outside the project folder:** nothing that the setup tool puts there, except the short link described above when the path needs one. The compilers' temporary files go into `work\tools\caches\temp`, which is emptied after a build. Windows itself notes which programs ran (its Prefetch folder, Windows Security's history), and the graphics driver keeps its shader cache in your `AppData\Local` once a game runs. Only the Linux version needs more: WSL 2, a part of Windows that has to be turned on once.

## Check this PC

**Tools** page, **Check this PC** (or `setup.bat doctor` in a Command Prompt) lists every tool with its version and folder, and under it, for each missing or wrong piece, **why** the build needs it and the exact **fix**: the button that downloads it with your approval, or what to do yourself. It also warns about what on this PC tends to break Windows builds: Smart App Control, a folder inside OneDrive, the Microsoft Store's Python, a 32-bit Python, Windows on ARM, a proxy that Git doesn't know about, little free space. **Copy** puts the whole result on the clipboard.

The **Set up** page says the same in one line under **What to build**: what this build will download (you approve the list first) and what is missing, for the options ticked; it is worked out again a moment after an option changes. <!-- [acct2-decomp] 2026-11-05 -->

Every build's log starts with the setup tool's and Python's versions and Windows' version, then the tools it found (with versions and paths) and the same notes. When a command fails and the cause is known, the error message ends with **What to do:**. To report a problem, use **Log**, **Make bug report...**: it zips the newest logs with user, computer and folder names removed.

## Smart App Control

Windows 11 can have **Smart App Control** switched on (mostly on PCs that came with Windows 11 or where it was installed fresh). It stops every program that has no known signature. The games are compiled on your PC, so they have none, and Windows would refuse to start them, whoever builds them. `setup.bat` therefore looks first, says so and asks before it does anything; with `--yes` it stops there.

It can be turned off in Windows Security, **App & browser control**, **Smart App Control settings**. There is no exception for single programs, and a Windows 11 without the updates of spring 2026 (before build 26100.8116 or 26200.8116) can't turn it on again without a reset of the PC, so this is your choice to make. The setup tool never changes it.

## When a build stops

| You see | Why | What to do |
|---|---|---|
| "Windows protected your PC" when starting `setup.bat` | SmartScreen: the file came from the internet | **More info**, **Run anyway**. Or before extracting: right-click the zip, **Properties**, tick **Unblock**. |
| "The setup tool's files aren't next to this setup.bat" | `setup.bat` was started from inside the zip | Extract the whole zip first (right-click, **Extract All**). |
| "Smart App Control is on" | See above | See above. |
| "The download didn't work", "The downloaded file isn't the expected one" (`setup.bat`, for Python) | No connection, or something between this PC and GitHub cut the file off or changed it | Check the connection and run `setup.bat` again. Or install the 64-bit Python from [python.org](https://www.python.org/downloads/windows/) with "tcl/tk and IDLE" ticked. |
| "The Python in ... doesn't start" | An antivirus took a file out of it | Restore it from the antivirus's quarantine, then run `setup.bat` again. |
| "This Windows has no curl.exe and tar.exe" | Windows 10 older than version 1803 | Update Windows, or install Python yourself as above. |
| "The window needs Tkinter" | The Python it was started with was installed without "tcl/tk and IDLE" | Run `setup.bat`, which brings one that has it. |
| `Filename too long` | A path went over Windows' 260 characters | Move the project folder to a short path like `C:\Games\COD3`, or turn on long paths (Windows 11: Settings, System, For developers, **Enable long paths**). |
| `SSL certificate problem` | An antivirus's web shield or a company proxy intercepts HTTPS | `git config --global http.sslBackend schannel` in a Command Prompt (Git then uses Windows' certificates), or switch the HTTPS scanning off while building. |
| `Could not resolve host`, `Failed to connect`, `early EOF` | No connection, or a proxy | Check the connection and build again (it continues). Behind a proxy: `set HTTPS_PROXY=http://<proxy>:<port>` in a Command Prompt, then start `setup.bat` from that window. |
| `Access is denied`, `being used by another process`, `Permission denied` | A file the build had to change was open | Close the game and any File Explorer window in the work folder; move the project out of OneDrive; if your antivirus keeps doing it, add the project folder to its exclusions. Then **Build**. |
| `Access is denied` with a "Unauthorized changes blocked" notice | Windows Security's Controlled folder access guards Documents, Desktop, Pictures, Videos and Music | Move the project folder to a folder like `C:\Games\COD3`, or allow the programs (Windows Security, Virus & threat protection, Ransomware protection). "Check this PC" warns about it when Windows lets it read the setting. |
| "Call of Duty 3 is running" | Windows can't replace a running program | Close the game, then **Build**. |
| `Patch ... doesn't apply` | The SDK checkout was changed by hand or half-done | Delete `work\rexglue-sdk` and build again. (Patches whose line endings were changed to CRLF are converted back by the tool.) |
| "contains a virus or potentially unwanted software", "Application Control policy has blocked this file", or the log says a file the build made has disappeared | Windows Security, another antivirus or Smart App Control stopped a program the build uses or has just made | Restore the file from your antivirus's quarantine, or add the work folder (the setup tool names it) to its exclusions. Windows Security: Virus & threat protection, Protection history; Manage settings, Exclusions. Kaspersky, Norton, Avast, Bitdefender, ESET and the others: their Quarantine (or Reports) and their Exclusions (or Exceptions). Then **Build**: it goes on where it stopped. <!-- [acct2-decomp] 2026-11-05 --> |
| Out of memory, the PC freezes | Too many build threads for the memory | Lower "Build threads" (Set up page, "Show more options"). |
| Builds are very slow | Antivirus real-time scanning of every compiled file | Optional: add the project folder to Windows Security's exclusions (Virus & threat protection, Manage settings, Exclusions). Your choice; the build works without it. |

**PowerShell's execution policy** doesn't matter: the setup tool runs no PowerShell scripts.

**Line endings.** `.bat` files must keep Windows line endings (CRLF) and the patches Linux ones (LF). Git takes care of that through `.gitattributes`; a zip from the release page has them right too.

## Known limits

- **Black Ops** has the campaign and Zombies; its multiplayer isn't built yet.
- **Map packs** are loaded by Call of Duty 3 and World at War. Call of Duty 2, Call of Duty 4 and Black Ops don't load theirs yet.
- What was tried, and where: see "Checked" below.

## Checked

**On a Windows 11 laptop, 2026-12-22** (Core Ultra 9 275HX, a normal user account, no Visual Studio):

- `setup.bat build --no-waw --yes` built Call of Duty 3, campaign and multiplayer, from its disc image in 16 minutes with 12 build threads: exit code 0. The output folder took 9.1 GB; the tools and the SDK that were kept took 3.0 GB.
- The build used the Python that `setup.bat` brings and the tool's own llvm-mingw, Ninja, Rust and glslang. Git and CMake were on that laptop already and were used from there.
- Outside the project folder these stayed as they were: Rust's entry in Windows' list of programs, the user's PATH and the root of `C:`. Windows Security and the firewall asked nothing. Smart App Control was off.
- Built a second time as on a PC that has nothing, with that laptop's own Git, CMake, Python, Rust and 7-Zip hidden from the tool: exit code 0 after 16 minutes, every tool downloaded into `work\tools`, and again nothing changed outside.
- That second build was played there, on the laptop's own graphics card. The campaign ran at all seven frame rate limits in one start; the laptop was hot and slowed itself down, so 20, 60, 144 and no limit show what it reached: 5.0, 10.0, 19.3, 30.0, 58.6, 141.0 and 158.3 frames a second. A match with one player ran at 60.0. Both ended with exit code 0.
- With a changed program file from the disc, the game stopped with its message and exit code 6. Both `.exe` files carry the game's icon.

**On the project's Linux PC, 2026-12-22:**

- Every download in the table above was fetched from its address and matched its SHA-256.
- `setup.bat`'s own steps were played in Wine's command prompt: Python found, downloaded and unpacked; a changed file refused and deleted; Smart App Control on, off and only watching; with questions and with `--yes`.
- The setup tool's own tests (`python3 -B -m unittest discover -s COD_3_WAW_Setup-tool/tests`).

**Not run:** the Linux version made on Windows (WSL 2), Windows on ARM.
