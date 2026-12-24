"""Call of Duty 2, World at War, Call of Duty 4 and Black Ops (Xbox 360) recompiled for PC from your own disc, the
same way Call of Duty 3 is: the same ReXGlue SDK, patches and toolchain, Linux and Windows.
[waw-decomp] (owner 2026-11-08 13:02: "Please include cod2 WAW and cod4 within this release"; 2026-11-07 11:49:
"the setup tool says rust, but it should be the same as cod3's SDK / Vulkan and Dx12").

Each game's port is a folder next to Call of Duty 3's recomp/ (recomp_cod2/, recomp_waw/, recomp_cod4/,
recomp_bo1/). A build here:

1. Checks the disc: an Xbox 360 disc image (.iso) or a folder copied from the disc, whose programs (default.xex,
   default_mp.xex) are the ones the port's tables were made for (their SHA-1s below).
2. Copies the disc's files into <output>/<game>/assets: the game reads them from there.
3. Builds the ReXGlue SDK, exactly as Call of Duty 3's build does (Pipeline.sdk; one SDK serves every game, and a
   work folder kept from Call of Duty 3's build is reused as it is).
4. Copies the port into <work>/<game>, the programs into its assets/, translates their PowerPC code (the codegen)
   and compiles it with CMake against the SDK.
5. Packs each program with the libraries it needs into <output>/<game>/bin (and bin-windows for the Windows version
   made on Linux), with launchers and <game>.json. Steps 4 and 5 are the same for Linux and Windows: what differs
   is the kit they are given (game_kit.py).

Graphics are the SDK's Xenos GPU emulation for now (Vulkan on Linux and Windows), as for Call of Duty
3 before its native renderer; each game's native renderer comes later from its own chat. The disc is only read; what
runs is the recompiled code.

Plain logic, no Tk, so the tests run without Tkinter.
"""
from __future__ import annotations

import hashlib
import shutil
import threading
import time
from dataclasses import dataclass, field, replace
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple

from . import binaries, deps, disc_programs, game_settings, packaging, port_hd, rippers, sdk_builds, upscale
from .common import (IS_LINUX, IS_WINDOWS, Log, SetupError, dir_size, exe_name, free_space,
                     host_triple, human, is_within, overlaps, read_json, refuse_running, resolved,
                     safe_rmtree, sha1_file, write_json)
from .game_kit import GameKit
from .pipeline import (BINARIES_SIZE, TOOL_VERSION, WORK_NEEDED_RECOMP, BuildOptions, Pipeline, Step,
                       linux_launcher)
from .common import project_link  # [waw-decomp] 2026-11-16 (rc2-paths)
from .xiso import XisoImage


@dataclass(frozen=True)
class Program:
    """One program of a game: the campaign or the multiplayer one."""
    name: str            # the executable's name: cod2, cod2mp ...
    xex: str             # its program on the disc
    sha1: str            # the disc program's SHA-1 the port was made for
    label: str           # "Campaign", "Multiplayer"
    project: str = ""    # its CMake project, relative to the port's folder ("" = the port's own; "mp" for cod4mp)
    # Where the codegen reads the program, relative to the port's folder.
    asset_dir: str = "assets"

    @property
    def codegen_target(self) -> str:
        return f"{self.name}_codegen"


@dataclass(frozen=True)
class Port:
    id: str
    name: str                     # "Call of Duty 2"
    template: str                 # the port's folder next to the setup tool
    programs: Tuple[Program, ...]
    disc_size: int                # about how big the disc's files are
    settings_prefix: str          # the port's own settings (cod2_..., waw_..., cod4_...)
    skip_films: str = ""          # its "skip the start-up films" setting, if it has one
    fov: str = ""                 # its field of view setting, if it has one
    fov_whole: bool = False       # [f2-menus] that setting takes whole degrees (cod2_fov is an integer)
    max_fps: str = ""             # its frame limit setting, if it has one
    # [f2-menus] 2026-11-10 That setting's own range and what its 0 means, as each port defines it (cod2_max_fps:
    # 0 = none, up to 1000; waw_max_fps and cod4_max_fps: 0 = the game's own limit, up to 1000).
    max_fps_top: int = 1000
    max_fps_zero: str = "none"
    max_fps_default: int = 0      # what the port starts with when its file has no line for it
    # Projects that build another folder's sources from ../recomp/src (Call of Duty 3's test pad).
    uses_cod3_src: bool = False
    native_renderer: bool = True   # its CMake file builds the project's ngl_vk/ in, which needs glslc
    # [portable-1221] The names where "Call of Duty: ..." up to its colon would not say which game it is.
    short: str = ""               # on buttons and in labels: "Black Ops"
    launcher: str = ""            # its Linux launcher, without the .sh
    known_limits: str = ""        # what to know before building it, in one sentence ("" = nothing)

    @property
    def short_name(self) -> str:
        return self.short or self.name.split(":")[0]

    @property
    def launcher_title(self) -> str:
        return self.launcher or self.name.split(":")[0]

    @property
    def graphics(self) -> str:    # who draws it, for the Set up page
        return ("the game's native renderer" if self.native_renderer else
                "the ReXGlue SDK's emulation of the Xbox 360's graphics chip") + ", on Vulkan on Windows and Linux"

    @property
    def cmake_prefix(self) -> str:   # what its CMake file's own settings start with
        return self.settings_prefix.rstrip("_").upper()

    @property
    def subdir(self) -> str:      # <output>/<id> and <work>/<id>
        return self.id

    @property
    def manifest(self) -> str:
        return f"{self.id}.json"

    def program(self, name: str) -> Program:
        for p in self.programs:
            if p.name == name:
                return p
        raise KeyError(name)

    @property
    def projects(self) -> List[str]:
        """Its CMake projects, in build order: the port's folder first."""
        out: List[str] = []
        for p in self.programs:
            if p.project not in out:
                out.append(p.project)
        return out


COD2 = Port("cod2", "Call of Duty 2", "recomp_cod2", (
    Program("cod2", "default.xex", "16da73ad198bea9f8203063ddb51172508064fb0", "Campaign"),
    # cod2mp is built from mp/ as a subfolder of the port's own project (its manifest reads ../assets).
    Program("cod2mp", "default_mp.xex", "5c9672b2f3a9178192a6fab533ecd0d513ec3280", "Multiplayer"),
), disc_size=5_600_000_000, settings_prefix="cod2", skip_films="cod2_skip_intro_movies", max_fps="cod2_max_fps",
    fov="cod2_fov", fov_whole=True,   # [f2-menus] 2026-11-10 the port has cod2_fov; the Play page had no row for it
    max_fps_default=60,
    # [acct2-main] 2026-11-28 its F2 window (and the PC keys and mouse look, cod2_pc_input.cpp) is built from Call of
    # Duty 3's recomp/src/f2 as World at War's and Call of Duty 4's are: without the folder the work copy built no F2
    # window at all, and since 11-25 stopped at f2/f2_screenshot.h on both systems
    uses_cod3_src=True)

WAW = Port("waw", "Call of Duty: World at War", "recomp_waw", (
    Program("waw", "default.xex", "9972cdb7c1bf2f54c6ef7d58c9eb3b6d4a724708", "Campaign"),
), disc_size=7_300_000_000, settings_prefix="waw", fov="waw_fov", max_fps="waw_max_fps",
    max_fps_zero="the game's own limit", uses_cod3_src=True, short="World at War")

COD4 = Port("cod4", "Call of Duty 4: Modern Warfare", "recomp_cod4", (
    Program("cod4", "default.xex", "2f3148ca7e4c17140e0d44714e204f570197af51", "Campaign"),
    # cod4mp is a project of its own in mp/, with its own assets/ for the codegen.
    Program("cod4mp", "default_mp.xex", "9d2f0236a318f36e31930d01cbe15df641af2f54", "Multiplayer", project="mp",
            asset_dir="mp/assets"),
), disc_size=7_000_000_000, settings_prefix="cod4", skip_films="cod4_skip_intro_movies", fov="cod4_fov",
    max_fps="cod4_max_fps",   # [f2-menus] 2026-11-10 the port has cod4_max_fps; the Play page had no row for it
    max_fps_zero="the game's own limit",   # [menus-native] 2026-11-24 up to 1000 (was 250), as cod4_max_fps
    uses_cod3_src=True)

# [portable-1221] 2026-12-22 (owner: "yes it [...] can. We have tests for black ops."): its folder was there, only this
# list left it out. One program holds the campaign and Zombies; the multiplayer one (default_mp.xex) has no project yet.
BO1 = Port("bo1", "Call of Duty: Black Ops", "recomp_bo1", (
    Program("bo1", "default.xex", "177af142c223a49b126c47b59555dd0a87a45541", "Campaign and Zombies"),
), disc_size=7_300_000_000, settings_prefix="bo1", uses_cod3_src=True, native_renderer=False,
    short="Black Ops", launcher="Call of Duty Black Ops",
    known_limits="Black Ops has the campaign and Zombies, no multiplayer yet.")

PORTS: Dict[str, Port] = {p.id: p for p in (COD2, WAW, COD4, BO1)}
PORT_ORDER = ("cod2", "waw", "cod4", "bo1")

# What a port's build adds to the work folder besides the SDK (the copy, the translated code and the objects).
WORK_NEEDED_PORT = 6 * 1024 ** 3


def port(port_id: str) -> Port:
    try:
        return PORTS[port_id]
    except KeyError:
        raise SetupError(f"Unknown game {port_id!r}: one of {', '.join(PORT_ORDER)}.") from None


# ---------------------------------------------------------------------- the disc
@dataclass
class Disc:
    path: Path
    is_image: bool
    sha1: Dict[str, str]       # program name -> its SHA-1 on this disc ("" = not there)
    size: int

    def has(self, program: Program) -> bool:
        return bool(self.sha1.get(program.name))


def read_disc(p: Port, text: str) -> Disc:
    """The disc at `text` (an image or a folder): its programs' SHA-1s. Reads only."""
    if not text.strip():
        raise SetupError(f"Choose the {p.name} Xbox 360 disc image (.iso), or a folder copied from the disc.")
    path = resolved(Path(text.strip()).expanduser())
    if not path.exists():
        raise SetupError(f"{path} doesn't exist.")
    sums: Dict[str, str] = {}
    if path.is_dir():
        for prog in p.programs:
            f = path / prog.xex
            sums[prog.name] = sha1_file(f) if f.is_file() else ""
        return Disc(path, False, sums, dir_size(path))
    with XisoImage(path) as img:
        for prog in p.programs:
            sums[prog.name] = hashlib.sha1(img.read(prog.xex)).hexdigest() if img.find(prog.xex) else ""
        return Disc(path, True, sums, img.total_size)


def check_disc(p: Port, text: str, force_unknown: bool = False) -> Tuple[Optional[Disc], str]:
    """(the disc, one line for the Set up page). A disc whose campaign program isn't the one the port knows is
    refused (the port's tables name addresses in that program), unless `force_unknown`. A missing or unknown
    multiplayer program only leaves multiplayer out."""
    try:
        disc = read_disc(p, text)
    except SetupError as e:
        return None, str(e)
    except (OSError, ValueError) as e:
        return None, f"Couldn't read {text}: {e}"
    campaign = p.programs[0]
    got = disc.sha1.get(campaign.name, "")
    if not got:
        return None, (f"No {campaign.xex} in {disc.path.name}: this isn't a {p.name} Xbox 360 disc "
                      "(or the folder isn't the disc's top folder).")
    if got != campaign.sha1 and not force_unknown:
        return None, disc_programs.other_edition(campaign.name, campaign.xex, got)
    notes = []
    for prog in p.programs[1:]:
        s = disc.sha1.get(prog.name, "")
        if not s:
            notes.append(f"no {prog.xex}, so no {prog.label.lower()}")
        elif s != prog.sha1:
            notes.append(f"no {prog.label.lower()}: " + disc_programs.other_edition(prog.name, prog.xex, s))
    line = f"{p.name}: the disc the port knows ({human(disc.size)})"
    if got != campaign.sha1:
        line = f"{p.name}: an unknown {campaign.xex}, built anyway (expect errors or crashes)"
    return disc, line + ("; " + "; ".join(notes) if notes else "") + "."


def buildable(p: Port, disc: Disc, force_unknown: bool = False) -> List[Program]:
    """The programs this disc can build: the campaign, and each other program whose SHA-1 is the known one."""
    out = []
    for i, prog in enumerate(p.programs):
        s = disc.sha1.get(prog.name, "")
        if s and (s == prog.sha1 or (i == 0 and force_unknown)):
            out.append(prog)
    return out


# ---------------------------------------------------------------------- the build
class PortPipeline(Pipeline):
    """Call of Duty 3's pipeline, with its steps for one port instead: the checks, the tools, the disc's files,
    the SDK (shared, unchanged), the game's translation and compile, the Windows version, the finish and the
    cleanup."""

    def __init__(self, p: Port, source: str, opts: BuildOptions, log: Log, cancel: threading.Event,
                 on_step: Optional[Callable[[int, int, str], None]] = None):
        # Nothing of Call of Duty 3's own: no CoD3 disc, no World at War rip, no texture work. [pkg-1215]
        # 2026-12-15 the Linux version is an AppImage of the port's own or a plain bin/ folder, as the player picks
        # (opts.appimage, the shared "Linux version" setting), as Call of Duty 3's is.
        super().__init__(replace(opts, cod3_source="", waw_steam="", waw_xbox360="", waw_pc_disc="",
                                 waw_map_packs=[], upscale_textures=False, trace_build=False,
                                 binaries_only=False, build_recomp=True, only_steps=[]),
                         log, cancel, on_step)
        self.port = p
        self.port_src = resolved(Path(source.strip()).expanduser()) if source.strip() else None
        self.root = self.out / p.subdir           # <output>/<game>
        self.port_assets = self.root / "assets"
        self.disc: Optional[Disc] = None
        self.programs: List[Program] = []
        self.exe_rels: Dict[str, Dict[str, str]] = {}   # "linux"/"windows" -> program -> path in <output>/<game>
        self.files_rel: Dict[str, List[str]] = {}
        # [setup-layout] 2026-11-24 HD textures (c3w/port_hd.py): with "Upscale textures with waifu2x" on and
        # something to make it from (World at War: its disc's fastfiles; the others: textures saved by the game),
        # the build also makes the game's HD pack. The flag is taken from the options as given: the base class
        # above was handed upscale_textures=False so none of Call of Duty 3's texture steps run here.
        self.hd = bool(opts.upscale_textures) and port_hd.has_source(p.id, self.root)
        self.rip: Optional[Path] = None

    # Call of Duty 3's pipeline asks these.
    @property
    def game_name(self) -> str:
        return self.port.name

    @property
    def game_folder(self) -> Path:
        return self.root

    def _title_xex(self) -> Optional[Path]:
        return self.port_assets / self.port.programs[0].xex   # [pkg-1215] the disc's title picture is the icon

    @property
    def protected(self) -> List[Path]:
        return [q for q in (self.port_src, self.out) if q]

    @property
    def _needs_rust(self) -> bool:
        # Only the HD textures need the ripper, and only when none that fits is at hand (one an earlier Call of
        # Duty 3 build left in <output>/tools, or a release download's prebuilt one).
        return getattr(self, "hd", False) and not self._output_rip() and \
            rippers.needs_build(self.tool_root, self.runner)

    def _output_rip(self) -> Optional[Path]:
        rip = self.out / "tools" / exe_name("rip")
        return rip if rip.is_file() and rippers.works(rip, self.runner) else None

    def install_plan(self, recomp: bool) -> list:
        items = super().install_plan(recomp)
        if self.hd and not deps._portable_ok(self.tools_dir, upscale.portable_key()):
            items.append(deps.tool_install(upscale.portable_key(), self.work_real / "tools"))   # waifu2x
        return items

    @property
    def wsl_linux(self) -> bool:
        return False   # a port's Linux version is built on Linux

    @property
    def port_proj(self) -> Path:
        return self.work / self.port.subdir

    def steps(self) -> List[Step]:
        name = self.port.name
        steps = [Step("Checking inputs", self.preflight, "inputs"), Step("Tools", self.dependencies, "tools"),
                 Step(f"{name}: the disc's files", self.port_files, "assets"),
                 Step("ReXGlue SDK", self.sdk, "sdk")]
        if self.native:
            steps.append(Step(f"Recompiling {name}", self.port_build, "recompile"))
        if self.cross_windows:
            steps.append(Step(f"{name}: the Windows version", self.port_windows, "windows"))
        if self.hd:
            steps.append(Step(f"{name}: HD textures", self.port_hd_textures, "hd"))
        steps += [Step("Finishing", self.port_finish, "finish"), Step("Cleaning up", self.cleanup, "cleanup")]
        return steps

    # ------------------------------------------------------------------ 1. inputs
    def preflight(self) -> None:
        p = self.port
        if not (self.tool_root / p.template / "CMakeLists.txt").exists():
            raise SetupError(f"The port's folder is missing ({self.tool_root / p.template}). Keep {p.template}, "
                             "recomp and patches next to the setup tool.")
        if not self.port_src or not self.port_src.exists():
            raise SetupError(f"Choose the {p.name} Xbox 360 disc image (.iso), or a folder copied from it.")
        if not self.o.output_dir:
            raise SetupError("Choose an output folder.")
        if host_triple() not in ("linux-amd64", "win-amd64"):
            raise SetupError(f"Unsupported system {host_triple()}: the build supports 64-bit x86 Linux and Windows.")
        if IS_WINDOWS and self.o.build_linux and not self.o.build_windows:
            raise SetupError(f"{p.name}'s Linux version is built on Linux. Tick the Windows version here.")
        if not (self.native or self.cross_windows):
            raise SetupError("Tick at least one version of the game to build (Linux and/or Windows).")
        if self.native:
            refuse_running(p.name, self.root / "bin")
        if IS_WINDOWS and self.o.build_linux:
            self.log.info(f"{p.name}: only the Windows version is made on Windows; build the Linux one on Linux.")
        for q in self.protected:
            if overlaps(self.work, q):
                raise SetupError(f"The work folder {self.work} overlaps {q}. Pick a separate work folder "
                                 "(it is deleted at the end).")
        if self.port_src.is_dir() and overlaps(self.port_src, self.root):
            raise SetupError(f"The output folder and the {p.name} disc folder can't contain each other.")

        disc, line = check_disc(p, str(self.port_src), self.o.force_unknown_iso)
        if not disc:
            raise SetupError(line)
        self.log.info(line)
        self.disc = disc
        self.programs = buildable(p, disc, self.o.force_unknown_iso)
        self.log.info("Building: " + ", ".join(f"{q.name} ({q.label.lower()})" for q in self.programs))
        if p.known_limits:
            self.log.info(p.known_limits)

        builds = int(self.native) + int(self.cross_windows)
        need_out = BINARIES_SIZE * builds
        if not self._files_in_place():
            need_out += disc.size
        sdk_there = sdk_builds.for_system(IS_WINDOWS).is_installed(self.sdk_src)
        need_work = (0 if sdk_there else WORK_NEEDED_RECOMP) + WORK_NEEDED_PORT * builds
        free_out, free_work = free_space(self.out), free_space(self.work)
        self.log.info(f"Output: {self.root}  (needs ~{human(need_out)}, {human(free_out)} free)")
        self.log.info(f"Work:   {self.work}  (needs ~{human(need_work)}, {human(free_work)} free)")
        if free_out < need_out:
            raise SetupError(f"Not enough space in the output folder: need ~{human(need_out)}.")
        if free_work < need_work:
            raise SetupError(f"Not enough space in the work folder: need ~{human(need_work)}.")
        self.root.mkdir(parents=True, exist_ok=True)

    def _files_in_place(self) -> bool:
        """The disc's files are in <output>/<game>/assets already (a rebuild), by the campaign program's SHA-1."""
        f = self.port_assets / self.port.programs[0].xex
        return f.is_file() and self.disc is not None and \
            sha1_file(f) == self.disc.sha1.get(self.port.programs[0].name)

    # ------------------------------------------------------------------ 2. the disc's files
    def port_files(self) -> None:
        assert self.disc and self.port_src
        if self._files_in_place() and dir_size(self.port_assets) >= self.disc.size:
            self.log.info(f"{self.port.name}'s files are in {self.port_assets} already.")
            return
        if self.port_src.is_dir():
            if resolved(self.port_src) == resolved(self.port_assets):
                return
            self.log.info(f"Copying {self.port.name}'s files from {self.port_src}")
        else:
            self.log.info(f"Extracting {self.port_src.name} (read only) into {self.port_assets}")
        # [portable-1221] 2026-12-22: a file of the same size is kept, but not when the folder holds another disc's
        again = disc_programs.holds_another_disc(self.port_assets, self.port.programs[0].xex,
                                                 self.disc.sha1.get(self.port.programs[0].name, ""))
        if again:
            self.log.info(f"The files in {self.port_assets} aren't this disc's: every file is taken again.")
        disc_programs.take_files(self.port_src, self.port_assets, self.log, self.cancel, "assets", again=again)

    # ------------------------------------------------------------------ 3. translate and compile
    def _copy_port(self) -> None:
        """The port's folder -> <work>/<game>; only changed files are written, so ninja rebuilds only what they
        touch. Then each program into the assets/ folder its codegen reads."""
        src = self.tool_root / self.port.template
        n = 0
        for f in src.rglob("*"):
            rel = f.relative_to(src)
            if f.is_dir() or "__pycache__" in rel.parts or rel.parts[:1] in (("out",), ("assets",)):
                continue
            d = self.port_proj / rel
            if not d.exists() or d.read_bytes() != f.read_bytes():
                d.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(f, d)
                n += 1
        self.log.info(f"{self.port.template}: {n} file(s) copied into {self.port_proj}")
        for prog in self.programs:
            have = self.port_assets / prog.xex
            dest = self.port_proj / prog.asset_dir / prog.xex
            if not dest.exists() or sha1_file(dest) != sha1_file(have):
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(have, dest)
        # A program the disc lacks must not be built from an older copy.
        for prog in self.port.programs:
            if prog not in self.programs:
                stale = self.port_proj / prog.asset_dir / prog.xex
                if stale.exists():
                    stale.unlink()

    def _project_dir(self, project: str) -> Path:
        return self.port_proj / project if project else self.port_proj

    def _extra_args(self) -> List[str]:
        """inputkit/ for every port; Call of Duty 3's recomp/src for the ports that build its test pad from there."""
        # [waw-decomp] 2026-11-16 (rc2-paths): through the project folder's plain link (common.project_link) when its
        # path has characters a build tool chokes on: the port's CMakeLists.txt lists sources under it unquoted, so a
        # ";" in a folder's name split them
        tool_root = project_link() / self.tool_root.name
        # [input-port] 2026-11-24: the project's inputkit/ (the input code every game shares), which each port's mouse
        # code needs. The port's copy in the work folder can't find it two folders up as a build in place does.
        args = [f"-DINPUTKIT_DIR={(project_link() / 'inputkit').as_posix()}"]
        if self.port.uses_cod3_src:
            args.append(f"-DCOD3_RECOMP_SRC={(tool_root / 'recomp' / 'src').as_posix()}")
        # [waw-decomp] 2026-12-08 native-gaps a0: the project's ngl_vk/ (the native renderer), which the port's copy in
        # the work folder can't find two folders up either: without it <port>_native_vulkan had nothing to draw with
        # ("no ngl_vk (no ngl_vk/ folder found)" in every port build) and the emulated GPU drew instead.
        # [pkg-1215] 2026-12-15 put back (it had dropped out of this file; the waw lighting lane found it).
        if self.port.native_renderer:
            args.append(f"-D{self.port.cmake_prefix}_NGL_VK_DIR={(project_link() / 'ngl_vk').as_posix()}")
        return args

    def _glslc_names(self) -> Sequence[str]:
        """FindVulkan's name for glslc, ngl_vk's own and the one of the port's CMake file."""
        if not self.port.native_renderer:
            return ()
        return "Vulkan_GLSLC_EXECUTABLE", "NGL_VK_GLSLC", f"{self.port.cmake_prefix}_NGL_VK_GLSLC"

    def _projects(self) -> List[Tuple[str, List[Program]]]:
        """(project, its programs) for the programs this disc builds; cod2mp builds inside the port's own."""
        out: List[Tuple[str, List[Program]]] = []
        for project in self.port.projects:
            progs = [q for q in self.programs if q.project == project]
            if progs:
                out.append((project, progs))
        return out

    def _translate_and_compile(self, kit: GameKit) -> Dict[str, Path]:
        """Configure, codegen (each program), configure again (the generated source list), compile; for each
        project. Returns each program's executable."""
        assert self.tc
        env = self.tc.env
        exes: Dict[str, Path] = {}
        for project, progs in self._projects():
            src = self._project_dir(project)
            build = src / "out" / "build" / kit.build_name
            self._start_over_if_unfit(kit, src, build)
            configure = self._configure_command(kit, src, build, *self._extra_args(), *self._ngl_vk_args())
            self.runner.run(configure, cwd=src, env=env)
            for prog in progs:
                self.log.info(f"Translating {prog.name} ({prog.xex}) to C++...")
                self.runner.run([self.tc.cmake, "--build", build, "--target", prog.codegen_target], cwd=src, env=env,
                                quiet=True, line_filter=self._ninja_progress(f"{prog.name} codegen"))
                self._record_disc_program(prog)
            self.runner.run(configure, cwd=src, env=env)
            self.log.info(f"Compiling {', '.join(q.name for q in progs)} ({kit.label}) with {self.o.jobs} threads...")
            self.runner.run([self.tc.cmake, "--build", build, "--parallel", str(self.o.jobs)], cwd=src, env=env,
                            quiet=True, line_filter=self._ninja_progress(f"{self.port.id} ({kit.label})"))
            exes.update((prog.name, self._compiled_program(kit, build, prog)) for prog in progs)
        return exes

    def _record_disc_program(self, prog: Program) -> None:
        """[portable-1221] 2026-12-22 Which disc the code was translated from, beside that code: generated/ in the
        folder of the program's own manifest. The game compares it with the file in its folder at its start."""
        own = self.port_proj / "mp"   # cod2mp and cod4mp keep their manifest and code in mp/
        folder = own if (own / f"{prog.name}_manifest.toml").is_file() else self.port_proj
        disc_programs.record(prog.name, folder / "generated", self.port_proj / prog.asset_dir / prog.xex)

    @staticmethod
    def _compiled_program(kit: GameKit, build: Path, program: Program) -> Path:
        name = kit.program_file(program.name)
        for folder in (build, build / "mp"):   # cod2mp is built in a folder of cod2's build
            if (folder / name).is_file():
                return folder / name
        raise SetupError(f"The build finished but {name} was not made; see the log.")

    def _compile_and_pack(self, kit: GameKit, bindir: Path) -> Tuple[List[Path], Dict[str, Path]]:
        """The port's programs made with `kit`, packed into `bindir` with all they need. Returns the files packed and
        each program's executable (both where the build has them)."""
        self._copy_port()
        exes = self._translate_and_compile(kit)
        files = self._with_libraries(kit, list(exes.values()), self.port.name)
        self._pack(files, bindir, kit.system, exes)
        if kit.system == "windows":
            self._brand_windows([bindir / exe.name for exe in exes.values()])   # [pkg-1215]
        else:
            icon = packaging.write_window_icon(bindir, self.title_png())
            self.files_rel[kit.system] += [f"{bindir.name}/{name}" for name in icon]
        return files, exes

    def port_build(self) -> None:
        """This system's own version."""
        files, exes = self._compile_and_pack(self.own_kit, self.root / "bin")
        if IS_WINDOWS:
            return
        if self.o.appimage:
            self._port_appimage(files, exes)
        else:
            self._remove_port_appimage()

    def port_windows(self) -> None:
        """The Windows version, made on Linux with llvm-mingw against the SDK's Windows build, as cod3.exe is."""
        self._compile_and_pack(self._windows_sdk(), self.root / "bin-windows")

    # [pkg-1215] 2026-12-15 (owner: "each game we decomp will need exe, appimage, or bin options ... make sure each
    # game can be play independent of having another game"): the Linux version as one AppImage in the game's own
    # folder, <output>/<game>/<Name>-x86_64.AppImage, holding every program (campaign and multiplayer) and the
    # libraries bin/ held; the game's files, settings and userdata stay next to it (each port's runtime finds its
    # folder from $APPIMAGE). Failing that (no appimagetool, a failed pack), the bin/ folder just made stays.
    @property
    def appimage_name(self) -> str:
        return appimage_name(self.port)

    def _port_appimage(self, files: Sequence[Path], exes: Dict[str, Path]) -> None:
        tool = deps.find_appimagetool(self.tools_dir, self.runner, self.log, self.cancel)
        if not tool:
            self.log.warn(f"No appimagetool; {self.port.name}'s Linux version stays a plain bin/ folder.")
            return
        names = [q.name for q in self.port.programs if q.name in exes]
        spec = packaging.AppImageSpec(self.appimage_name, self.port.id, f"{self.port.name} (recomp)", names)
        maker = packaging.AppImageMaker(tool, self.work, self.runner.run, self.log.warn, binaries.elf_section_end)
        target = self.root / self.appimage_name
        bindir = self.root / "bin"
        if not maker.make(spec, [bindir / f.name for f in files], self.title_png(), target,
                          env=self.tc.env if self.tc else None):
            self.log.warn(f"{self.port.name}'s Linux version stays a plain bin/ folder.")
            return
        safe_rmtree(bindir, self.root, [q for q in self.protected if q != self.out], self.log)
        self.exe_rels["linux"] = {name: target.name for name in names}
        self.files_rel["linux"] = [target.name]
        packaging.write_icon_files(self.root, self.port.id, self.title_png())
        self.log.info(f"{self.port.name} (linux): one AppImage, {target}")

    def _remove_port_appimage(self) -> None:
        """A plain bin/ folder this time: the AppImage an earlier build left goes, so nothing starts an old game."""
        old = self.root / self.appimage_name
        if old.is_file() and not old.is_symlink() and is_within(old, self.root):
            old.unlink()
            packaging.UnpackedAppImage(old).remove()   # [portable-1221] and the copy a PC without FUSE unpacked from it
            self.log.info(f"Removed the AppImage an earlier build made ({old.name}): this build's bin/ folder "
                          "replaces it.")

    def _pack(self, files: Sequence[Path], bindir: Path, system: str, exes: Dict[str, Path]) -> None:
        if bindir.exists():
            safe_rmtree(bindir, self.root, [q for q in self.protected if q != self.out], self.log)
        bindir.mkdir(parents=True)
        for f in files:
            try:
                shutil.copy2(f, bindir / f.name)
            except OSError as e:
                raise SetupError(f"Couldn't write {bindir / f.name} ({e}). Close {self.port.name} if it is "
                                 "running, then press Build again.") from None
        rel = bindir.relative_to(self.root).as_posix()
        self.exe_rels[system] = {name: f"{rel}/{path.name}" for name, path in exes.items()}
        self.files_rel[system] = [f"{rel}/{f.name}" for f in files]
        self.log.info(f"{self.port.name} ({system}): " + ", ".join(f.name for f in files))

    # ------------------------------------------------------------------ 4. finish
    # ------------------------------------------------------------------ 4. HD textures
    def port_hd_textures(self) -> None:
        """Optional, as Call of Duty 3's upscaling is: a failure is reported and the build goes on; the game then
        uses an earlier pack, if any, or its own textures. Only Cancel stops it."""
        try:
            rip = self._output_rip()
            if not rip:
                assert self.tc
                rip = rippers.install_copy(rippers.get_rip(self.tool_root, self.work / "rust-target",
                                                           self.tools_dir, self.tc.cargo, self.o.jobs, self.runner, self.log,
                                                           env=self.tc.env), self.out)
            tool = deps.fetch_portable(upscale.portable_key(), self.tools_dir, self.runner, self.log, self.cancel)
            settings = upscale.Settings(self.o.upscale_model, self.o.upscale_noise, self.o.upscale_scale)
            count = port_hd.build(rip, self.root, tool, self.work / "upscale", settings, self.o.jobs, self.runner,
                                  self.log, self.cancel, port_id=self.port.id)
        except (SetupError, OSError) as e:
            if self.cancel.is_set():
                raise
            earlier = " The pack from an earlier build stays in use." if port_hd.pack_ready(self.root) else ""
            self.log.warn(f"{self.port.name}'s HD textures weren't made: {e}.{earlier} The game is not affected.")
            return
        if count is not None:
            self.log.info(f"HD texture pack ready: {count} textures in {port_hd.pack_dir(self.root)}. The game "
                          "uses them while \"HD textures\" is on (its Play page).")

    def port_finish(self) -> None:
        p = self.port
        (self.root / "userdata").mkdir(exist_ok=True)
        if IS_LINUX and "linux" in self.exe_rels:
            for prog in p.programs:
                script = self.root / launcher_name(p, prog)
                if prog.name in self.exe_rels["linux"]:
                    image = self.exe_rels["linux"][prog.name].endswith(".AppImage")   # [pkg-1215]
                    script.write_text(linux_launcher(prog.name, appimage=image, image=self.appimage_name,
                                                     selector="C3W_PROGRAM"), encoding="utf-8")
                    script.chmod(0o755)
                elif script.exists():
                    script.unlink()
        manifest_path = self.root / p.manifest
        manifest = read_json(manifest_path)
        manifest.update({
            "game": p.id,
            "tool_version": TOOL_VERSION,
            "built": time.strftime("%Y-%m-%d %H:%M:%S"),
            "platform": host_triple(),
            "disc": {q.name: (self.disc.sha1.get(q.name, "") if self.disc else "") for q in p.programs},
            "programs": [q.name for q in self.programs],
        })
        for system in ("linux", "windows"):
            if system in self.exe_rels:
                manifest[f"exe_{system}"] = self.exe_rels[system]
                manifest[f"files_{system}"] = self.files_rel[system]
        write_json(manifest_path, manifest)
        where = ", ".join(f"{s}: {self.root / v[self.programs[0].name]}" for s, v in self.exe_rels.items())
        self.log.info(f"{p.name} is built ({where}). Start it from the {p.name} tab's Play page, or with the "
                      "launcher in its folder.")


# [pkg-1215] as Call of Duty 3's CoD3-x86_64.AppImage
APPIMAGE_NAMES = {"cod2": "CoD2", "waw": "WaW", "cod4": "CoD4", "bo1": "BlackOps"}


def appimage_name(p: Port) -> str:
    """[pkg-1215] The port's AppImage in its folder: CoD2-x86_64.AppImage, WaW-x86_64.AppImage, CoD4-x86_64.AppImage,
    BlackOps-x86_64.AppImage."""
    return f"{APPIMAGE_NAMES.get(p.id, p.id)}-x86_64.AppImage"


def launcher_name(p: Port, prog: Program) -> str:
    """The Linux launcher next to the game: 'Call of Duty 2.sh', 'Call of Duty 2 Multiplayer.sh'."""
    return f"{p.launcher_title}{' Multiplayer' if prog.label == 'Multiplayer' else ''}.sh"


def run_build(p: Port, source: str, opts: BuildOptions, log: Log, cancel: threading.Event,
              on_step: Optional[Callable[[int, int, str], None]] = None) -> str:
    """Builds one port; returns the line for the Done note."""
    pipe = PortPipeline(p, source, opts, log, cancel, on_step)
    pipe.run()
    return f"{p.name} is built in {pipe.root}."


# ---------------------------------------------------------------------- play
# [setup-layout] 2026-12-01 native only (owner 2026-12-01 10:55 UTC): Vulkan is the one graphics API, as for
# Call of Duty 3. The Play page has no Graphics API row any more; on Windows every start passes Vulkan, so a "d3d12"
# line an older tool or F2 left in the game's settings file no longer picks Direct3D 12, and the next Save or Play
# rewrites it.
GRAPHICS_API = "vulkan"


@dataclass
class PlayOptions:
    """The Play page's settings for one port: passed on the command line, so the game's own settings file is left
    as the player made it."""
    program: str = ""            # "" = the campaign
    fullscreen: bool = False
    mute: bool = False
    skip_films: bool = False
    fov: float = 0.0             # 0 = the game's own
    max_fps: int = -1            # -1 = the port's own default
    # [setup-layout] 2026-11-24 c3w/port_hd.py: the HD pack when there is one, and saving the textures it's made from
    hd_textures: bool = True
    capture_textures: bool = False
    hd_build: bool = True        # make the pack at Build when textures are saved (kept here with the other two)
    extra: List[str] = field(default_factory=list)

    def problems(self, p: Port) -> List[str]:
        out = []
        if self.program and self.program not in [q.name for q in p.programs]:
            out.append(f"no program {self.program!r} in {p.name}")
        if self.fov and not (40.0 <= self.fov <= 140.0):
            out.append("the field of view goes from 40 to 140")
        if self.max_fps not in (-1,) and not (0 <= self.max_fps <= p.max_fps_top):
            out.append(f"the frame limit goes from 0 ({p.max_fps_zero}) to {p.max_fps_top}")
        return out

    def arguments(self, p: Port) -> List[str]:
        # [f2-menus] 2026-11-10 (owner: "check the cod3 tab for references. Also check for redundancy"): nothing is
        # passed for an unticked box. "--fullscreen=false" at every start undid the display mode chosen in the
        # game's F2 window, the fault Call of Duty 3's Play page had with its old "Start in a window" box.
        args = ["--fullscreen=true"] if self.fullscreen else []
        if self.mute:
            args.append("--audio_mute=true")
        if self.skip_films and p.skip_films:
            args.append(f"--{p.skip_films}=true")
        if self.fov and p.fov:
            args.append(f"--{p.fov}={round(self.fov)}" if p.fov_whole else f"--{p.fov}={self.fov:g}")
        if self.max_fps >= 0 and p.max_fps:
            args.append(f"--{p.max_fps}={self.max_fps}")
        if IS_WINDOWS:   # [setup-layout] 2026-12-01 native only: always Vulkan (see GRAPHICS_API)
            args.append(f"--{p.settings_prefix}_graphics_api={GRAPHICS_API}")
        return args + list(self.extra)

    def to_settings(self, p: Port) -> dict:
        k = f"port_{p.id}_"
        return {k + "program": self.program, k + "fullscreen": self.fullscreen, k + "mute": self.mute,
                k + "skip_films": self.skip_films, k + "fov": int(round(self.fov)), k + "max_fps": self.max_fps,
                k + "hd_textures": self.hd_textures,
                k + "capture_textures": self.capture_textures, k + "hd_build": self.hd_build}

    @classmethod
    def from_settings(cls, p: Port, s: dict) -> "PlayOptions":
        k = f"port_{p.id}_"
        o = cls()
        if isinstance(s.get(k + "program"), str):
            o.program = s[k + "program"]
        for name in ("fullscreen", "mute", "skip_films", "hd_textures", "capture_textures", "hd_build"):
            if isinstance(s.get(k + name), bool):
                setattr(o, name, s[k + name])
        if isinstance(s.get(k + "fov"), (int, float)) and not isinstance(s.get(k + "fov"), bool):
            o.fov = float(s[k + "fov"])
        if isinstance(s.get(k + "max_fps"), int) and not isinstance(s.get(k + "max_fps"), bool):
            o.max_fps = s[k + "max_fps"]
        return o


# ---------------------------------------------------------------------- the game's own settings file
# [f2-menus] 2026-11-10 (owner 18:01: "check the cod3 tab for references. Also check for redundancy"; 18:13: "Your
# suggestions seem good."). The Play page's Settings rows are the game's own settings, in <program>.toml in the
# game's folder (cod2.toml, cod2mp.toml ...): the file the game reads at start and its F2 window writes. One copy, as
# Call of Duty 3's Game settings; nothing of them is passed on the command line from the Play page any more.
def settings_file_name(p: Port, program: str = "") -> str:
    return f"{program or p.programs[0].name}.toml"


def game_settings_of(p: Port) -> List["game_settings.Setting"]:
    """The settings the Play page has a row for, with each one's own name, range and default in that port."""
    setting = game_settings.Setting
    out = [setting("fullscreen", "Fullscreen", "Fill the screen instead of a window.", "bool", default=True),
           setting("audio_mute", "Mute", "No sound.", "bool", default=False)]
    if p.skip_films:
        out.append(setting(p.skip_films, "Skip the start-up films", "Straight to Press START.", "bool", default=False))
    if p.fov:
        out.append(setting(p.fov, "Field of view", "Degrees; 0 = the game's own.", "int", min=0, max=160, default=0,
                           decimal=not p.fov_whole))
    if p.max_fps:
        out.append(setting(p.max_fps, "Frame limit", f"Frames a second; 0 = {p.max_fps_zero}.", "int", min=0,
                           max=p.max_fps_top, default=p.max_fps_default))
    # [setup-layout] 2026-12-01 kept (no row) so the file's line can be set back to Vulkan; see GRAPHICS_API
    out.append(setting(f"{p.settings_prefix}_graphics_api", "Graphics API", "Vulkan, the one graphics API.",
                       "choice", ((GRAPHICS_API, "Vulkan"),), default=GRAPHICS_API, platforms=("windows",)))
    return out


def load_game_settings(p: Port, output: Path, program: str = "") -> Tuple[dict, set]:
    """(each setting's value in <output>/<game>/<program>.toml, or its default; the settings the file has a line
    for)."""
    folder, name, settings = Path(output) / p.subdir, settings_file_name(p, program), game_settings_of(p)
    found = game_settings.read_values(folder, name)
    values = game_settings.load(folder, settings=settings, file_name=name)
    # [setup-layout] 2026-12-01 native only: a graphics API line other than Vulkan ("d3d12", "auto") counts as not
    # loaded, so the Play page's Vulkan differs from it and the next Save or Play writes Vulkan over it
    api = f"{p.settings_prefix}_graphics_api"
    if api in values and found.get(api, GRAPHICS_API) != GRAPHICS_API:
        del values[api]
    return values, {s.key for s in settings if any(n in found for n in s.names)}


def save_game_settings(p: Port, output: Path, values: dict, program: str = "") -> None:
    """Change only `values` in that file, the rest of it kept byte for byte; SetupError while the game runs."""
    game_settings.save(Path(output) / p.subdir, values, settings=game_settings_of(p),
                       file_name=settings_file_name(p, program),
                       exes=[n for q in p.programs for n in (q.name, q.name + ".exe")])


def installed(p: Port, output: Path) -> Optional[dict]:
    """The port's manifest in <output>/<game>, when a build finished there."""
    m = read_json(Path(output) / p.subdir / p.manifest)
    return m if m.get("game") == p.id else None


def play_command(p: Port, output: Path, opts: PlayOptions) -> Tuple[Optional[List[str]], str]:
    """(the command that starts the chosen program, "" ) or (None, why it can't start)."""
    m = installed(p, output)
    if not m:
        return None, f"Build {p.name} first (its Set up page)."
    system = "windows" if IS_WINDOWS else "linux"
    exes = m.get(f"exe_{system}") or {}
    prog = opts.program or p.programs[0].name
    rel = exes.get(prog) if isinstance(exes, dict) else None
    if not rel:
        built = ", ".join(exes) if isinstance(exes, dict) and exes else "nothing"
        return None, (f"{p.name}'s {'Windows' if IS_WINDOWS else 'Linux'} version of {prog} isn't built "
                      f"(built: {built}).")
    exe = Path(output) / p.subdir / rel
    if not exe.is_file():
        return None, f"{exe} is gone; build {p.name} again."
    problems = opts.problems(p)
    if problems:
        return None, "; ".join(problems) + "."
    multiplayer = p.program(prog).label == "Multiplayer" if prog in [q.name for q in p.programs] else False
    hd = port_hd.arguments(Path(output) / p.subdir, opts.hd_textures, opts.capture_textures, multiplayer)
    # [pkg-1215] one AppImage holds every program: its AppRun takes the first argument as the one to start
    pick = [packaging.PROGRAM_ARG + prog] if exe.name.endswith(".AppImage") else []
    return [str(exe), *pick, *opts.arguments(p), *hd], ""


def last_build(p: Port, output: Path) -> str:
    m = installed(p, output)
    if not m:
        return "Not built yet."
    progs = ", ".join(m.get("programs") or [])
    return f"Built {m.get('built', '?')} with setup tool {m.get('tool_version', '?')}: {progs}."


__all__ = ["Program", "Port", "PORTS", "PORT_ORDER", "COD2", "WAW", "COD4", "BO1", "port", "Disc", "read_disc",
           "check_disc", "buildable", "PortPipeline", "run_build", "PlayOptions", "play_command", "installed",
           "last_build", "launcher_name", "appimage_name", "GRAPHICS_API", "settings_file_name", "game_settings_of",
           "load_game_settings", "save_game_settings"]
