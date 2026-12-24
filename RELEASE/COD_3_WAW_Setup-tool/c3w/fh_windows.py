"""Finest Hour for Windows: fh.exe, built with llvm-mingw ([acct2-fh] 2026-11-28, owner 11-28 11:23: "Every game
needs to work on both windows and linux. Make this an absolute rule.").

The same build Big Red One's Windows version has (c3w/bro_windows.py, whose parts are used here unchanged): one pinned
llvm-mingw for Windows x86-64 (on Windows the Windows download, on Linux the Linux one Call of Duty 3's Windows
version uses), SDL3 built once as a static library, the Vulkan import library made from the loader's vulkan-1.def,
Dear ImGui for the F2 window, glslc (or glslang behind bro_glslc.py on Windows). The sources come from Call of Duty 3's
SDK when it is in the same work folder at its pinned commits, else they are fetched once into tools/ after the same
approval list as Big Red One's. Both systems' compilers make the same program for the same target.

What is Finest Hour's own: fh/CMakeLists.txt's names (FH_GEN_DIR, FH_SDL3_*, FH_GLSLC, FH_IMGUI_DIR,
FH_FFMPEG_SOURCE_DIR), the films' FFmpeg (its 4.4 source, built by fh/cmake/fh_ffmpeg.cmake with this compiler: Call of
Duty 3's SDK's when it is in the work folder, else the same commit, fetched once: film_source), the program's name
(fh.exe) and its launcher (play.bat). The recipe is the one waw-decomp-fh2's fh_build2.sh proved on 2026-11-24 (fh.exe
built and run, also from a folder with every character Windows allows in its name).

fh.exe is linked statically: it needs only Windows' own DLLs and the Vulkan loader (vulkan-1.dll, which every Vulkan
driver installs). Its imports are checked after the build (bro_windows.check_imports).
"""
from __future__ import annotations

import threading
from pathlib import Path
from typing import Callable, List, Optional

from . import bro_windows
from .common import Install, Log, Runner, SetupError

EXE = "fh.exe"
LAUNCHER_BAT = "play.bat"
BUILD_SUBDIR = "build-windows"      # <work>/fh/build-windows (the Linux build is <work>/fh/build)

# RECOMP_GUEST_LOCK=1 as play.sh has it: one guest thread at a time, as on the console's one CPU (fh/README.md).
LAUNCHER_BAT_TEXT = "\r\n".join([
    "@echo off",
    "rem Call of Duty: Finest Hour, built by the COD3 setup tool from your own disc. Starts the game with its files",
    "rem in game\\ and its saves in saves\\; its settings are in fh.toml here (the F2 window changes them too). The",
    "rem setup tool's Play page has the same start with options.",
    "setlocal",
    'set "here=%~dp0"',
    'if not defined RECOMP_GUEST_LOCK set "RECOMP_GUEST_LOCK=1"',
    'if not exist "%here%saves" mkdir "%here%saves"',
    'if not exist "%here%logs" mkdir "%here%logs"',
    '"%here%bin\\fh.exe" "%here%game" "%here%saves" %*',
    ""])


# [portable-1221] 2026-12-22 On a Windows PC without Call of Duty 3's SDK the films were left out, with one line in the
# log. FFmpeg's source is now fetched there like SDL3's, so every Finest Hour has its films. FH's build uses nothing the
# project's SDK patches change in it (its configuration is fh/ffmpeg/), so both copies make the same program.
def film_downloads(sdk_ffmpeg: Optional[Path], tools: Path, git: Optional[Path], runner: Runner) -> List[Install]:
    """FFmpeg's source for the approval list, when neither the SDK nor an earlier build left it in the work folder."""
    if sdk_ffmpeg or bro_windows.source_dir("FFmpeg", tools, git, runner):
        return []
    return [bro_windows.source_install("FFmpeg", tools)]


def film_source(sdk_ffmpeg: Optional[Path], tools: Path, git: Path, runner: Runner, log: Log) -> Path:
    """The folder with FFmpeg's source: the SDK's when it is there, else the pinned commit's, fetched once."""
    return sdk_ffmpeg or bro_windows.ensure_source("FFmpeg", tools, git, runner, log)


def configure_command(cmake: Path, ninja: Optional[Path], fh_src: Path, build: Path, toolchain: Path,
                      xboxrecomp: Path, gen: Path, libs: "bro_windows.Libraries", glslc: Path, python: str,
                      ffmpeg: Path) -> List[str]:
    """fh/CMakeLists.txt's configure for Windows (fh_build2.sh's windows case, with the setup tool's own parts)."""
    vk = Path(libs.vulkan_include).as_posix()
    glslc_s = Path(glslc).as_posix()
    return [str(cmake), "-S", str(fh_src), "-B", str(build), *bro_windows.generator_args(ninja),
            f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "-DCMAKE_BUILD_TYPE=Release",
            f"-DXBOXRECOMP_DIR={xboxrecomp}", f"-DFH_GEN_DIR={gen}", f"-DPython3_EXECUTABLE={python}",
            f"-DFH_SDL3_INCLUDE_DIR={Path(libs.sdl3_include).as_posix()}",
            f"-DFH_SDL3_LIBRARY={Path(libs.sdl3_library).as_posix()}",
            f"-DVulkan_INCLUDE_DIR={vk}", f"-DNGL_VK_VULKAN_INCLUDE_DIR={vk}",
            f"-DVulkan_LIBRARY={Path(libs.vulkan_library).as_posix()}",
            # glslc for fh's and ngl_vk's shaders (both look it up by name; given here, they take this one)
            f"-DVulkan_GLSLC_EXECUTABLE={glslc_s}", f"-DFH_GLSLC={glslc_s}", f"-DNGL_VK_GLSLC={glslc_s}",
            f"-DFH_IMGUI_DIR={Path(libs.imgui).as_posix()}", f"-DCMAKE_C_FLAGS={bro_windows.C_FLAGS}",
            # one program: libc++, libunwind and the C runtime's own parts inside fh.exe
            "-DCMAKE_EXE_LINKER_FLAGS=-static", f"-DFH_FFMPEG_SOURCE_DIR={Path(ffmpeg).as_posix()}"]


def cache_problems(cache_text: str) -> List[str]:
    """What the configure didn't find that the game can't do without (its pictures)."""
    out = []
    if "FH_GLSLC:FILEPATH=FH_GLSLC-NOTFOUND" in cache_text or "NGL_VK_GLSLC-NOTFOUND" in cache_text:
        out.append("glslc")
    if "Vulkan_INCLUDE_DIR:PATH=Vulkan_INCLUDE_DIR-NOTFOUND" in cache_text:
        out.append("the Vulkan headers")
    return out


def build(lay, host_git: Path, cmake: Path, ninja: Optional[Path], glslc_found: Optional[Path],
          sdk_ffmpeg: Optional[Path], jobs: int, runner: Runner, log: Log, cancel: threading.Event,
          line_filter: Optional[Callable[[str], None]] = None, keep: bool = False) -> Path:
    """fh.exe from the recompiled C in lay.gen (fh.py's Layout); returns it. sdk_ffmpeg: FFmpeg's source in the SDK,
    when the work folder has one. keep (cleanup off): the build folder of the last build is used again when it was
    configured the same way (bro_windows.configure_folder)."""
    tools = Path(lay.tools)
    toolchain_bin = bro_windows.fetch_toolchain(tools, runner, log, cancel)
    glslc = bro_windows.ensure_glslc(tools, glslc_found, log, cancel)
    src = {name: bro_windows.ensure_source(name, tools, host_git, runner, log) for name in bro_windows.COMMON_SOURCES}
    ffmpeg = film_source(sdk_ffmpeg, tools, host_git, runner, log)
    base = tools / "bro-windows"       # the toolchain file and SDL3, shared with Big Red One (the same compiler)
    base.mkdir(parents=True, exist_ok=True)
    sdl3_install = base / "sdl3"
    toolchain = base / "toolchain.cmake"
    bro_windows._write_if_changed(toolchain, bro_windows.toolchain_file_text(toolchain_bin, [sdl3_install]))
    inc, lib = bro_windows.ensure_sdl3(src["sdl3"], tools, cmake, ninja, toolchain, jobs, runner, log)
    out = Path(lay.work) / BUILD_SUBDIR
    vulkan_lib = bro_windows.vulkan_import_library(src["vulkan-loader"], toolchain_bin,
                                                   Path(lay.work) / "windows-libs", runner)
    libs = bro_windows.Libraries(inc, lib, src["vulkan-headers"] / "include", vulkan_lib, src["imgui"])
    log.info(f"Building the Windows version (fh.exe) with llvm-mingw; FFmpeg for the films: {ffmpeg}...")
    bro_windows.configure_folder(configure_command(cmake, ninja, lay.fh_src, out, toolchain, lay.xboxrecomp,
                                                   lay.gen, libs, glslc, bro_windows.console_python(), ffmpeg),
                                 out, keep, lay, runner, log)
    cache = out / "CMakeCache.txt"
    missing = cache_problems(cache.read_text(encoding="utf-8", errors="replace") if cache.is_file() else "")
    if missing:
        raise SetupError("The Windows build found no " + " and no ".join(missing) + ", so the game couldn't draw "
                         "anything.")
    runner.run([cmake, "--build", out, "-j", str(max(1, jobs))], line_filter=line_filter)
    exe = out / EXE
    if not exe.is_file():
        raise SetupError(f"The Windows build finished without {EXE} in {out}: see the log above.")
    names = bro_windows.check_imports(exe, toolchain_bin, runner)
    log.info(f"{EXE} imports: " + ", ".join(names))
    return exe


__all__ = ["EXE", "LAUNCHER_BAT", "LAUNCHER_BAT_TEXT", "BUILD_SUBDIR", "build", "configure_command",
           "cache_problems", "film_downloads", "film_source"]
