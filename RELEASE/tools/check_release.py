#!/usr/bin/env python3
"""[acct2-main] 2026-11-27 Checks that a release has everything it needs to build on Windows and on Linux.

    python3 tools/check_release.py                  # what tools/make_release.py would publish now
    python3 tools/check_release.py --tree RELEASE   # a copy: RELEASE/, or the RELEASE/ in your GitHub clone
    python3 tools/check_release.py --strict         # warnings fail too

Why: 2.55.1 reached players with a CMake file that read pause_options.toml, a file the release didn't have, so the
Windows build stopped at configure (owner 2026-11-27 10:46: "make a release protocol rule, it checks ALL dependencies
on for windows and linux building"). The rule is in AGENTS.md ("Releases").

Both platforms are checked in one pass. The check reads every #if/#ifdef branch, every if(WIN32)/else() block,
setup.bat and setup.sh alike, so a file only the Windows build needs is checked on Linux too.

What it checks:
  1. Files the release names. Each name must be in the release, or made or fetched during the setup
     (MADE_OR_FETCHED below, each with its reason). The names come from:
       - C and C++ #include "...";
       - paths in CMake files;
       - the setup tool's imports of its own modules;
       - paths in the start scripts.
     A missing name is an ERROR, and the message says whether the project has the file.
  2. Every release file is the project's current file. If not, it is STALE (a warning): the copy was made before a
     later change. A new project file that a release file names is an ERROR under 1.
  3. Downloads. Every download is in the setup tool's one list, data/dependencies.json, pinned: one version, https
     addresses on sites the list gives a reason for, and a SHA-256 (a git source: its full commit id). An address with
     a moving name ("latest", a branch) and a download named in the code instead of the list are ERRORs as well.
  4. Both platforms. Every program the list has for Linux or for Windows has a file for the other one too, or a
     reason in ONE_PLATFORM (a warning otherwise).
  5. SDK patches. Every patch number is used only once (an ERROR otherwise).
  7. Nothing private in the text (owner 2026-11-27 11:13). These are ERRORs:
     - a graphics card's model name (the owner's hardware is never published);
     - strong language (quotes of the owner keep their sense, with a word in [brackets] instead);
     - any word listed in dev/release/private_words.txt: names, drives and folders of the owner's machine. That
       file is never published, so this tool doesn't name them.
  6. Nothing else ships. Only make_release.py's folders and files are at the top of the release, and no built
     program is in it: a program is built on the player's machine, never shipped. Either one is an ERROR. A top
     folder of the project that make_release.py doesn't list is a note.

It doesn't replace the builds. A release still gets the Linux build and the Windows build (llvm-mingw from Linux)
from the copy, as AGENTS.md says. This check finds the missing files first, in seconds, and names them.
Exit status: 0 if nothing failed, 1 otherwise.
"""
from __future__ import annotations

import argparse
import ast
import fnmatch
import hashlib
import json
import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# ---------------------------------------------------------------------------------------------------------------
# What a release names but doesn't carry, and why that is fine. Patterns match the name as written in the file
# (fnmatch). Keep a reason on every line: someone reading a failure needs to know what makes or fetches the file.
# ---------------------------------------------------------------------------------------------------------------
MADE_OR_FETCHED: list[tuple[str, str]] = [
    # Made from the player's disc by the setup tool (the recompiler's output).
    ("generated/*", "the recompiler's output, made from the player's disc"),
    ("*_init.h", "the recompiler's output (generated/)"),
    ("*_init.cpp", "the recompiler's output (generated/)"),
    ("*_pch.h", "the recompiler's output (generated/)"),
    ("names.cpp", "made by gen_trace_names.cmake from the recompiler's output"),
    ("*_manifest.toml", "written beside the recomp by the setup tool's code generation (rexglue init)"),
    ("build_addresses.h", "written by tools/discmap for a non-USA disc (only with COD3_BUILD_ADDRESSES)"),
    # Made during the build from a file the release does carry: checked in made_from_release(), not listed here.
    # [rexglue-native thread2] 2026-12-15 debug builds of ngl_vk's shaders: ngl_vk/CMakeLists.txt compiles them from the
    # release's own mesh.vert, camo.vert, grass.vert, mesh.frag and camo.frag.
    ("*_loose.vert*", "made by ngl_vk's build from mesh.vert, camo.vert and grass.vert (NGL_VK_LOOSE_POSITION)"),
    ("*_zprobe.frag*", "made by ngl_vk's build from mesh.frag and camo.frag (NGL_VK_ZPROBE)"),
    # Fetched by the setup tool (it lists each download and waits for the player's approval).
    ("rex/*", "the ReXGlue SDK, fetched and patched by the setup tool"),
    ("vulkan_spirv/*", "the ReXGlue SDK's compiled shaders (SDK build)"),
    ("lzx.h", "libmspack, part of the ReXGlue SDK's thirdparty/"),
    ("system.h", "libmspack, part of the ReXGlue SDK's thirdparty/"),
    ("kernel.h", "xboxrecomp (XBOXRECOMP_DIR), fetched for Big Red One and Finest Hour"),
    ("src/kernel/kernel.h", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("usb/*", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("recomp_types.h", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("xbox_memory_layout.h", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("xbox_memory_layout.c", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("kernel_*.c", "xboxrecomp's kernel replacement (XBOXRECOMP_DIR)"),
    ("guest_vmem.c", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("icall_feedback.c", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("nv2a_flip_hold.c", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("recomp_trace.c", "xboxrecomp (XBOXRECOMP_DIR)"),
    ("platform/host_time.h", "xboxrecomp's own src/platform/ (XBOXRECOMP_DIR); fh_jobs.c uses it"),  # [relsync] 2026-12-08
    ("*_stand_ins_ids.h", "made by the port's recompiler step from the player's game"),
    ("libavcodec/*", "FFmpeg's source, fetched for Finest Hour's movies"),
    ("libavutil/*", "FFmpeg's source, fetched for Finest Hour's movies"),
    ("libavformat/*", "FFmpeg's source, fetched for Finest Hour's movies"),
    ("config_linux_x86_64.h", "FFmpeg's configuration, written by the setup tool for Finest Hour"),
    ("config_windows_x86_64.h", "FFmpeg's configuration, written by the setup tool for Finest Hour"),
    # System and SDK headers named in CMake checks (check_include_file and the like), from the toolchain.
    ("vulkan/*", "the Vulkan headers (system package on Linux, the SDK's copy on Windows)"),
    ("SDL3/*", "SDL3 (the SDK's thirdparty/)"),
    # [portable-1221] 2026-12-21 The packages xplat/cmake/XplatSdl3.cmake looks for in the SDK's install folder.
    ("SDL3Config.cmake", "SDL3's CMake package, installed by the ReXGlue SDK's build"),
    ("rexglueConfig.cmake", "the ReXGlue SDK's own CMake package, installed by its build"),
    ("renderdoc_app.h", "optional: RenderDoc's header, used only when it is installed"),
]
# CMake files whose file names all belong to a fetched project, with the reason.
FETCHED_CMAKE_FILES: dict[str, str] = {
    "fh/cmake/fh_ffmpeg.cmake": "lists FFmpeg's own source files (fetched)",
}
# CMake variables that point outside the release: build folders, fetched checkouts, the player's output.
OUTSIDE_VARIABLES: dict[str, str] = {
    # [bro1-native1] 2026-12-15
    "LIBSODIUM_SOURCE_DIR": "libsodium's source, unpacked: the setup tool fetches it (c3w/bro_windows.py DOWNLOADS, pinned)",
    "CMAKE_BINARY_DIR": "the build folder",
    "CMAKE_CURRENT_BINARY_DIR": "the build folder",
    "PROJECT_BINARY_DIR": "the build folder",
    "CMAKE_INSTALL_PREFIX": "where the build installs",
    "XBOXRECOMP_DIR": "the xboxrecomp checkout the setup tool fetches",
    "FH_GEN_DIR": "Finest Hour's recompiler output, made from the player's game",
    "BRO_GEN_DIR": "Big Red One's recompiler output, made from the player's game",
    "NGL_VK_SHADER_DIR": "ngl_vk's compiled shaders, in the build folder",
    "BRO_IMGUI_DIR": "Dear ImGui from the ReXGlue SDK's thirdparty/ (fetched)",
    "_bro_f2_sdk": "the ReXGlue SDK checkout (fetched)",
    "_fh_imgui": "Dear ImGui from the ReXGlue SDK's thirdparty/ (fetched)",
}
# Programs in data/dependencies.json for only one of the two platforms, with the reason.
ONE_PLATFORM: dict[str, str] = {
    "innoextract": "Linux uses the system's innoextract package",
    "llvm": "the compiler of the Linux versions; every Windows program is made with llvm-mingw",
    "glslang": "the shader compiler on Windows; Linux uses the system's glslc or glslang package",
    "git": "Linux uses the system's git",
    "python": "Linux uses the system's Python",
    "ubuntu": "the Linux system inside Windows' WSL 2",
    "appimagetool": "makes the Linux AppImage",
    "x64-zt": "a ripper its makers build for Windows only",
    "atian-cod-tools": "a ripper of which only the Windows release is listed",
}

SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".inl", ".inc", ".m", ".mm"}
CMAKE_PATH = re.compile(
    r"[A-Za-z0-9_${}./+-]+\.(?:c|cc|cpp|cxx|h|hpp|inc|in|toml|json|tsv|txt|cmake|py|rc|manifest|ico|png|ttf|otf|"
    r"glsl|vert|frag|comp|spv|bat|sh|ps1)\b")
# What a start script runs (programs and scripts; the files it writes, like logs, are not checked).
SCRIPT_PATH = re.compile(r"[A-Za-z0-9_.%~$-]*[\\/][A-Za-z0-9_./\\-]+\.(?:py|bat|cmd|sh|ps1|exe)\b")
DOWNLOAD_URL = re.compile(r"https://[^\s\"']+?\.(?:zip|tar\.gz|tgz|tar\.xz|tar\.bz2|7z|exe|msi|AppImage|whl|wsl)\b")
INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"')
CONDITION = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)")


@dataclass
class Report:
    errors: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)


class Tree:
    """The files of one release: a folder, or the list make_release.py would copy from the project."""

    def __init__(self, root: Path, files: list[Path]):
        self.root = root
        self.rel = sorted({p.relative_to(root).as_posix() for p in files})
        self.set = set(self.rel)
        self.by_name: dict[str, list[str]] = {}
        for r in self.rel:
            self.by_name.setdefault(r.rsplit("/", 1)[-1], []).append(r)

    def path(self, rel: str) -> Path:
        return self.root / rel

    def has(self, rel: str) -> bool:
        return rel in self.set

    def ends_with(self, name: str) -> list[str]:
        """Release files whose path ends with this name (an include path relative to some include folder)."""
        tail = name.rsplit("/", 1)[-1]
        return [r for r in self.by_name.get(tail, []) if r == name or r.endswith("/" + name)]


def explained(name: str) -> str:
    """Why a name the release doesn't carry is fine, or ''."""
    parts = name.replace("\\", "/").split("/")
    for pattern, reason in MADE_OR_FETCHED:
        if any(fnmatch.fnmatch("/".join(parts[i:]), pattern) for i in range(len(parts))):
            return reason
    return ""


# Names the release's CMake files declare as build outputs (file(WRITE), configure_file, OUTPUT, a build-folder
# variable), filled in by check_cmake's first pass.
BUILD_OUTPUTS: set[str] = set()
CMAKE_OUTPUT_LINE = re.compile(r"\b(file\s*\(\s*(WRITE|APPEND|GENERATE|CONFIGURE|COPY_FILE|DOWNLOAD)|configure_file\s*\(|"
                               r"OUTPUT\b|BYPRODUCTS\b)", re.I)


def made_from_release(tree: Tree, name: str) -> str:
    """A file the build makes from one the release carries, or ''."""
    if name.rsplit("/", 1)[-1] in BUILD_OUTPUTS:
        return "made during the build (a CMake file in the release writes it)"
    if tree.ends_with(name + ".in"):
        return f"made by CMake's configure_file from {name}.in"
    if name.endswith(".inc") and tree.ends_with(name[:-4]):
        return f"the compiled shader of {name[:-4]}"
    if name.endswith(".spv") and tree.ends_with(name[:-4]):
        return f"the compiled shader of {name[:-4]}"
    return ""


def read_text(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def resolve(tree: Tree, from_rel: str, name: str, also_root: bool = True) -> bool:
    name = name.replace("\\", "/")
    base = from_rel.rsplit("/", 1)[0] if "/" in from_rel else ""
    near = os.path.normpath(os.path.join(base, name)).replace("\\", "/")
    if tree.has(near) or (also_root and tree.has(os.path.normpath(name).replace("\\", "/"))):
        return True
    if any(tree.has(near.rstrip("/") + "/" + x) for x in ("CMakeLists.txt", "__init__.py")):
        return True
    return bool(tree.ends_with(name.lstrip("./")))


# Folders of the project never searched for a hint (builds, the player's files, private notes).
HINT_SKIP = {".git", "__pycache__", "target", "out", "build", "work", "output", "input", "dev", "logs", "results",
             "ripped", "userdata", "RELEASE", "Claude outputs", "node_modules"}
_all_project_files: Tree | None = None


def all_project_files() -> Tree:
    """Every file in the project, for saying where a missing file is (also those make_release.py leaves out)."""
    global _all_project_files
    if _all_project_files is None:
        _all_project_files = walk_folder(ROOT, HINT_SKIP)
    return _all_project_files


def missing(report: Report, tree: Tree, project: Tree | None, where: str, name: str) -> None:
    hint = ""
    if project is not None:
        clean = name.replace("\\", "/").lstrip("./")
        found = project.ends_with(clean) or all_project_files().ends_with(clean)
        if found:
            hint = f"; the project has it ({found[0]}) but the release doesn't"
    report.errors.append(f"{where}: names {name}, which is not in the release{hint}")


# ---- 1. names in C and C++ ------------------------------------------------------------------------------------

def check_includes(report: Report, tree: Tree, project: Tree | None) -> int:
    count = 0
    for rel in tree.rel:
        if Path(rel).suffix.lower() not in SOURCE_SUFFIXES:
            continue
        stack: list[str] = []  # the conditions around the current line
        for number, line in enumerate(read_text(tree.path(rel)).splitlines(), 1):
            c = CONDITION.match(line)
            if c:
                kind, rest = c.group(1), c.group(2)
                if kind in ("if", "ifdef", "ifndef"):
                    stack.append(rest)
                elif kind == "elif" and stack:
                    stack[-1] = rest
                elif kind == "else" and stack:
                    stack[-1] = "!" + stack[-1]
                elif kind == "endif" and stack:
                    stack.pop()
                continue
            m = INCLUDE.match(line)
            if not m:
                continue
            name = m.group(1)
            count += 1
            # Optional includes (__has_include) and test-program-only ones (a condition naming TEST) are skipped.
            if any("__has_include" in s or "TEST" in s for s in stack):
                continue
            if resolve(tree, rel, name) or explained(name) or made_from_release(tree, name):
                continue
            missing(report, tree, project, f"{rel}:{number}", name)
    return count


# ---- 1. names in CMake ----------------------------------------------------------------------------------------

def strip_cmake_comments(text: str) -> str:
    out = []
    for line in text.splitlines():
        quoted = False
        for i, ch in enumerate(line):
            if ch == '"':
                quoted = not quoted
            elif ch == "#" and not quoted:
                line = line[:i]
                break
        out.append(line)
    return "\n".join(out)


def _cmake_files(tree: Tree) -> list[str]:
    return [r for r in tree.rel if (r.endswith("CMakeLists.txt") or r.endswith(".cmake"))
            and r not in FETCHED_CMAKE_FILES]


def collect_build_outputs(tree: Tree) -> None:
    """Every file name a CMake file writes, or names under a build-folder variable: the build makes these."""
    BUILD_OUTPUTS.clear()
    for rel in _cmake_files(tree):
        for line in strip_cmake_comments(read_text(tree.path(rel))).splitlines():
            for token in CMAKE_PATH.findall(line.replace("%~dp0", "")):
                variables = re.findall(r"\$\{([A-Za-z0-9_]+)\}", token)
                writes = CMAKE_OUTPUT_LINE.search(line)
                if writes or (variables and (variables[0] in OUTSIDE_VARIABLES or "BINARY" in variables[0])):
                    BUILD_OUTPUTS.add(token.rsplit("/", 1)[-1])


def check_cmake(report: Report, tree: Tree, project: Tree | None) -> int:
    count = 0
    for rel in tree.rel:
        if not (rel.endswith("CMakeLists.txt") or rel.endswith(".cmake")) or rel in FETCHED_CMAKE_FILES:
            continue
        here = rel.rsplit("/", 1)[0] if "/" in rel else ""
        text = strip_cmake_comments(read_text(tree.path(rel)))
        for number, line in enumerate(text.splitlines(), 1):
            if re.match(r"\s*message\s*\(", line, re.I):
                continue  # words in a message, not files
            for token in CMAKE_PATH.findall(line.replace("%~dp0", "")):  # %~dp0: a .bat's own folder
                count += 1
                name = token
                for var in ("CMAKE_CURRENT_SOURCE_DIR", "CMAKE_CURRENT_LIST_DIR"):
                    name = name.replace("${" + var + "}", here or ".")
                variables = re.findall(r"\$\{([A-Za-z0-9_]+)\}", name)
                if variables and (variables[0] in OUTSIDE_VARIABLES or "BINARY" in variables[0]):
                    continue  # a build folder or a fetched checkout
                tail = re.sub(r"^.*\}/?", "", name)  # after the last variable: a path under some folder
                if not tail or (tail.startswith(".") and "/" not in tail):
                    continue  # an extension alone (${name}.cpp)
                if resolve(tree, rel, tail) or explained(tail) or made_from_release(tree, tail) \
                        or CMAKE_OUTPUT_LINE.search(line):
                    continue
                if variables:
                    missing(report, tree, project, f"{rel}:{number}", token + f" (if ${{{variables[0]}}} points "
                            "outside the release, add it to OUTSIDE_VARIABLES with the reason)")
                else:
                    missing(report, tree, project, f"{rel}:{number}", token)
    return count


# ---- 1. the setup tool's imports of its own modules -----------------------------------------------------------

def _guarded(node: ast.AST, parents: dict[ast.AST, ast.AST]) -> bool:
    """An import inside try: ... except ImportError (or ModuleNotFoundError) is optional."""
    p = parents.get(node)
    while p is not None:
        if isinstance(p, ast.Try):
            for h in p.handlers:
                names = [h.type] if not isinstance(h.type, ast.Tuple) else list(h.type.elts)
                if any(isinstance(n, ast.Name) and n.id in ("ImportError", "ModuleNotFoundError", "Exception")
                       for n in names if n is not None) or h.type is None:
                    return True
        p = parents.get(p)
    return False


def _module_file(tree: Tree, folder: str, dotted: str) -> bool:
    path = (folder + "/" if folder else "") + dotted.replace(".", "/")
    return tree.has(path + ".py") or tree.has(path + "/__init__.py")


def _name_in_package(tree: Tree, folder: str, package: str, name: str) -> bool:
    """from package import name: a submodule, or a name the package's __init__.py defines."""
    if _module_file(tree, folder, package + "." + name):
        return True
    init = (folder + "/" if folder else "") + package.replace(".", "/") + "/__init__.py"
    return tree.has(init) and re.search(r"\b" + re.escape(name) + r"\b", read_text(tree.path(init))) is not None


def check_python(report: Report, tree: Tree, project: Tree | None) -> int:
    """Imports of our own modules (the setup tool's c3w package, the tools beside each other) must resolve.
    Standard-library and outside packages are not ours: a top name the release has no module for is skipped."""
    count = 0
    for rel in tree.rel:
        if not rel.endswith(".py"):
            continue
        try:
            module = ast.parse(read_text(tree.path(rel)), filename=rel)
        except SyntaxError as e:
            report.errors.append(f"{rel}:{e.lineno}: does not parse as Python ({e.msg})")
            continue
        parents = {child: node for node in ast.walk(module) for child in ast.iter_child_nodes(node)}
        here = rel.rsplit("/", 1)[0] if "/" in rel else ""
        ancestors = [here]
        while ancestors[-1]:
            ancestors.append(ancestors[-1].rsplit("/", 1)[0] if "/" in ancestors[-1] else "")
        for node in ast.walk(module):
            if not isinstance(node, (ast.Import, ast.ImportFrom)) or _guarded(node, parents):
                continue
            if isinstance(node, ast.ImportFrom) and node.level:  # from . import x, from .x import y
                folder = here
                for _ in range(node.level - 1):
                    folder = folder.rsplit("/", 1)[0] if "/" in folder else ""
                count += 1
                if node.module:
                    if not _module_file(tree, folder, node.module):
                        missing(report, tree, project, f"{rel}:{node.lineno}",
                                (folder + "/" if folder else "") + node.module.replace(".", "/") + ".py")
                else:
                    for alias in node.names:
                        if not (_module_file(tree, folder, alias.name) or tree.has(folder + "/__init__.py")):
                            missing(report, tree, project, f"{rel}:{node.lineno}", f"{folder}/{alias.name}.py")
                continue
            dotted_names = [a.name for a in node.names] if isinstance(node, ast.Import) else [node.module or ""]
            for dotted in dotted_names:
                top = dotted.split(".")[0]
                folder = next((f for f in ancestors if _module_file(tree, f, top)), None)
                if folder is None:
                    continue  # the standard library or an outside package
                count += 1
                if not _module_file(tree, folder, dotted):
                    missing(report, tree, project, f"{rel}:{node.lineno}",
                            (folder + "/" if folder else "") + dotted.replace(".", "/") + ".py")
                elif isinstance(node, ast.ImportFrom) and tree.has(
                        (folder + "/" if folder else "") + dotted.replace(".", "/") + "/__init__.py"):
                    for alias in node.names:  # from c3w import deps: deps is a module or a name in __init__
                        if alias.name != "*" and not _name_in_package(tree, folder, dotted, alias.name):
                            missing(report, tree, project, f"{rel}:{node.lineno}",
                                    (folder + "/" if folder else "") + dotted.replace(".", "/") + f"/{alias.name}.py")
    return count


# ---- 1. names in the start scripts ----------------------------------------------------------------------------

def check_scripts(report: Report, tree: Tree, project: Tree | None) -> int:
    count = 0
    for rel in tree.rel:
        if "/" in rel or not rel.endswith((".bat", ".sh", ".ps1")):
            continue  # the start scripts at the top of the release
        for number, line in enumerate(read_text(tree.path(rel)).splitlines(), 1):
            if line.lstrip().startswith(("#", "REM", "rem", "::")):
                continue
            for token in SCRIPT_PATH.findall(line):
                name = re.sub(r"^(%~dp0|\$\(dirname[^)]*\)|\$\{?[A-Za-z_]+\}?)[\\/]?", "", token).replace("\\", "/")
                if "%" in name or "$" in name or name.startswith("/"):
                    continue
                count += 1
                if not (resolve(tree, rel, name) or explained(name)):
                    missing(report, tree, project, f"{rel}:{number}", name)
    return count


# ---- 2. stale copies ------------------------------------------------------------------------------------------

def file_hash(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def check_stale(report: Report, tree: Tree, project: Tree) -> None:
    stale = [r for r in tree.rel if project.has(r) and file_hash(tree.path(r)) != file_hash(project.path(r))]
    mr = _make_release()
    released = [r for r in tree.rel if ("/" in r and r.split("/")[0] in mr.RELEASE_TOP_DIRS)
                or r in mr.RELEASE_TOP_FILES]  # the rest is an ERROR already (check_contents)
    stale = [r for r in stale if r in released]
    gone = [r for r in released if not project.has(r)]
    new = [r for r in project.rel if not tree.has(r)]
    for r in stale:
        report.warnings.append(f"{r}: STALE, the project's copy has changed since this release was made")
    for r in gone:
        report.warnings.append(f"{r}: in the release but no longer in the project")
    if new:
        report.notes.append(f"{len(new)} project files the release doesn't have (an ERROR above if a release file "
                            f"names one): " + ", ".join(new[:12]) + (" ..." if len(new) > 12 else ""))


# ---- 3. and 4. the setup tool's downloads ---------------------------------------------------------------------

class DownloadListCheck:
    """Checks the setup tool's list of downloads, and that its code names no download of its own."""

    LIST = "COD_3_WAW_Setup-tool/data/dependencies.json"
    MOVING_NAME = re.compile(r"(?<!/pool)/(?:[\w.]+-)?(?:latest|master|main|continuous|nightly|HEAD)(?:/|\.|$)")

    def __init__(self, report: Report, tree: Tree) -> None:
        self.report = report
        self.tree = tree
        self.count = 0

    def run(self) -> int:
        """How many files and sources were checked."""
        self._code_names_no_download()
        if not self.tree.has(self.LIST):
            if any("/c3w/" in "/" + rel and rel.endswith("/dependency_table.py") for rel in self.tree.rel):
                self._error("it is missing, and the setup tool can't download anything without it")
            return self.count
        try:
            data = json.loads(read_text(self.tree.path(self.LIST)))
            for name, program in data["programs"].items():
                self._program(name, program, data["sites"])
            for name, source in [*data["sources"].items(), *data["sdk_parts"].items()]:
                self._source(name, source, data["sites"])
        except (ValueError, KeyError, TypeError, AttributeError) as problem:
            self._error(f"it can't be read ({problem!r})")
        return self.count

    def _error(self, text: str) -> None:
        self.report.errors.append(f"{self.LIST}: {text}")

    def _program(self, name: str, program: dict, sites: dict) -> None:
        if not re.search(r"\d", program["version"]):
            self._error(f'{name} is at "{program["version"]}", which is no version')
        for system, file in program["files"].items():
            self.count += 1
            what = f"{name} for {system}"
            if not re.fullmatch(r"[0-9a-f]{64}", file["sha256"]) or not file["size"] > 0:
                self._error(f"{what} has no SHA-256 and size")
            for address in file.get("places", program["places"]):
                self._address(what, address, sites)
                if not re.search(r"\{\w+\}|\d", address.replace("{name}", file["name"])):
                    self._error(f"{what}: {address} names no version")
        if "current_release" in program:   # its file does change: c3w/ripper_downloads.py asks the user then
            self._site(name, program["current_release"], sites)
            if not program.get("maker"):
                self._error(f"{name} has a current_release and doesn't say who its maker is")
        systems = {system.split()[0] for system in program["files"]}
        for here, other in (("linux", "windows"), ("windows", "linux")):
            if name != "rust" and here in systems and other not in systems and name not in ONE_PLATFORM:
                self.report.warnings.append(f"setup tool: {name} is there for {here} and not for {other} (add it, or a "
                                            "reason in ONE_PLATFORM)")

    def _source(self, name: str, source: dict, sites: dict) -> None:
        self.count += 1
        if not re.fullmatch(r"[0-9a-f]{40}", source["commit"]):
            self._error(f'{name} is at "{source["commit"]}", which is no full commit id')
        if not source["places"]:
            self._error(f"{name} has no place to come from")
        for address in source["places"]:
            self._address(name, address, sites)
        for archive in source.get("archives", ()):
            if not re.fullmatch(r"[0-9a-f]{64}", archive["sha256"]) or not archive["size"] > 0:
                self._error(f"{name}: a release archive has no SHA-256 and size")
            self._address(name, archive["address"], sites)

    def _address(self, what: str, address: str, sites: dict) -> None:
        self._site(what, address, sites)
        if self.MOVING_NAME.search(address):
            self._error(f"{what}: {address} can change under the same name")

    def _site(self, what: str, address: str, sites: dict) -> None:
        site = re.match(r"https://([^/@:]+)/", address)
        if not site:
            self._error(f"{what}: {address} is no plain https address")
        elif site.group(1) not in sites:
            self._error(f"{what}: the list doesn't say who runs {site.group(1)} and why it is trusted")

    def _code_names_no_download(self) -> None:
        for rel in self.tree.rel:
            if not (rel.endswith(".py") and "/c3w/" in "/" + rel):
                continue
            text = re.sub(r'"\s*\n\s*"', "", read_text(self.tree.path(rel)))   # an address split over two lines
            for match in DOWNLOAD_URL.finditer(text):
                line = text.count("\n", 0, match.start()) + 1
                self.report.errors.append(f"{rel}:{line}: names the download {match.group(0)} itself; it belongs in "
                                          f"{self.LIST}")


# ---- 5. SDK patches -------------------------------------------------------------------------------------------

def check_patches(report: Report, tree: Tree) -> int:
    seen: dict[str, str] = {}
    for rel in tree.rel:
        m = re.match(r"COD_3_WAW_Setup-tool/patches/(\d{4})-[^/]+\.patch$", rel)
        if not m:
            continue
        if m.group(1) in seen:
            report.errors.append(f"{rel}: patch number {m.group(1)} is also {seen[m.group(1)]}")
        seen[m.group(1)] = rel
    return len(seen)


# ---- 6. nothing else ships -----------------------------------------------------------------------------------

PROGRAM_MAGIC = {b"\x7fELF": "a Linux program", b"MZ": "a Windows program", b"\xcf\xfa\xed\xfe": "a macOS program"}


def _make_release():
    sys.path.insert(0, str(Path(__file__).resolve().parent))  # make_release.py sits beside this file
    import make_release  # noqa: E402
    make_release.ROOT = ROOT
    return make_release


def check_contents(report: Report, tree: Tree) -> int:
    mr = _make_release()
    for rel in tree.rel:
        parts = rel.split("/")
        if (len(parts) == 1 and rel not in mr.RELEASE_TOP_FILES | {"START-HERE.txt"}) or \
                (len(parts) > 1 and parts[0] not in mr.RELEASE_TOP_DIRS):
            report.errors.append(f"{rel}: not release content (tools/make_release.py RELEASE_TOP_DIRS/_FILES)")
            continue
        try:
            with open(tree.path(rel), "rb") as f:
                head = f.read(4)
        except OSError:
            continue
        for magic, what in PROGRAM_MAGIC.items():
            if head.startswith(magic) and not rel.endswith((".png", ".ico", ".bmp")):
                report.errors.append(f"{rel}: {what}; programs are built on the player's machine, not shipped")
    skip = mr.SKIP_DIRS | mr.TOP_ONLY_DIRS | {"config", "results", "launcher", "RELEASE"}
    for entry in sorted(ROOT.iterdir()):
        if entry.is_dir() and entry.name not in mr.RELEASE_TOP_DIRS and entry.name not in skip \
                and not entry.name.startswith("."):
            report.notes.append(f"{entry.name}/ is not released (add it to RELEASE_TOP_DIRS if it is source)")
    return len(tree.rel)


# ---- 7. nothing private in the text ---------------------------------------------------------------------------

GPU_MODEL = re.compile(r"\b(RTX|GTX) ?\d{3,4}\b|\bGeForce [A-Z0-9]|\bRadeon (RX|Pro) ?\w|\bArc A\d{3}\b")
STRONG_LANGUAGE = re.compile(r"(?i)\bfuck\w*|\bshit\w*|\bcunt\b|\bkill you\b")
# Third-party data whose own words aren't ours to change (controller names and the like).
TEXT_CHECK_SKIP = {"COD_3_WAW_Setup-tool/data/input/gamecontrollerdb.txt"}
TEXT_SUFFIXES = SOURCE_SUFFIXES | {".md", ".txt", ".py", ".rs", ".toml", ".tsv", ".json", ".cmake", ".patch", ".sh",
                                   ".bat", ".ps1", ".frag", ".vert", ".comp", ".glsl", ".rc", ".in", ".yml", ".yaml"}


def private_words() -> list[re.Pattern]:
    """dev/release/private_words.txt: one regular expression a line (# comments). Never published."""
    path = ROOT / "dev" / "release" / "private_words.txt"
    out = []
    for line in read_text(path).splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            try:
                out.append(re.compile(line, re.I))
            except re.error as e:
                print(f"warning: dev/release/private_words.txt: {line!r} is not a pattern ({e})")
    return out


def check_text(report: Report, tree: Tree) -> int:
    words = private_words()
    count = 0
    for rel in tree.rel:
        if rel in TEXT_CHECK_SKIP or (Path(rel).suffix.lower() not in TEXT_SUFFIXES and Path(rel).suffix):
            continue
        count += 1
        for number, line in enumerate(read_text(tree.path(rel)).splitlines(), 1):
            if GPU_MODEL.search(line):
                report.errors.append(f"{rel}:{number}: names a graphics card model ({GPU_MODEL.search(line).group(0)})")
            if STRONG_LANGUAGE.search(line):
                report.errors.append(f"{rel}:{number}: strong language (put a word in [brackets] instead)")
            if any(w.search(line) for w in words):
                report.errors.append(f"{rel}:{number}: a private word (dev/release/private_words.txt)")
    if not words:
        report.notes.append("dev/release/private_words.txt is missing or empty: private words not checked")
    return count


# ---------------------------------------------------------------------------------------------------------------

def project_tree() -> Tree:
    """The files tools/make_release.py would publish now."""
    return Tree(ROOT, _make_release().files_to_copy())


def walk_folder(folder: Path, skip: set[str]) -> Tree:
    files = []
    for here, dirs, names in os.walk(folder):
        dirs[:] = [d for d in dirs if d not in skip]
        files += [Path(here) / n for n in names]
    return Tree(folder, files)


def folder_tree(folder: Path) -> Tree:
    """A release copy on disk (git's own folder and build output left out)."""
    return walk_folder(folder, {".git", "__pycache__", "out", "target"})


def check(tree: Tree, project: Tree | None) -> Report:
    report = Report()
    collect_build_outputs(tree)
    counts = {
        "C/C++ includes": check_includes(report, tree, project),
        "CMake paths": check_cmake(report, tree, project),
        "setup tool imports": check_python(report, tree, project),
        "start-script paths": check_scripts(report, tree, project),
        "downloads": DownloadListCheck(report, tree).run(),
        "SDK patches": check_patches(report, tree),
        "release files": check_contents(report, tree),
        "text files for private words": check_text(report, tree),
    }
    if project is not None and project.root != tree.root:
        check_stale(report, tree, project)
    report.notes.insert(0, f"{len(tree.rel)} files; checked " + ", ".join(f"{n} {k}" for k, n in counts.items()))
    return report


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tree", type=Path, help="a release copy to check (default: what make_release.py would copy)")
    ap.add_argument("--strict", action="store_true", help="warnings fail too")
    ap.add_argument("--no-project", action="store_true", help="with --tree: don't compare with this project")
    ap.add_argument("--project-root", type=Path, help="the project folder (default: the one holding this tool)")
    args = ap.parse_args(argv)
    if args.project_root:
        global ROOT
        ROOT = args.project_root.resolve()
    project = project_tree()
    if args.tree:
        tree = folder_tree(args.tree.resolve())
        report = check(tree, None if args.no_project else project)
    else:
        report = check(project, project)
    for title, lines in (("ERROR", report.errors), ("warning", report.warnings), ("note", report.notes)):
        for line in lines:
            print(f"{title}: {line}")
    failed = bool(report.errors) or (args.strict and bool(report.warnings))
    print(f"\n{'FAILED' if failed else 'OK'}: {len(report.errors)} errors, {len(report.warnings)} warnings "
          "(Windows and Linux checked together)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
