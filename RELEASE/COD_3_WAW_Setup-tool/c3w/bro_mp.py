"""Big Red One's multiplayer program (bromp), built after the campaign from the same disc. [bro1-native1] 2026-12-15

The disc holds two programs: default.xbe (the campaign) and codmp_xboxf.xbe (multiplayer). The game starts the other
one from its menus, and so does the port (bro/src/runtime/bro_relaunch.c): bromp lies next to bro and takes the same
game and saves folders. It is built with the campaign's own steps (bro.py's) on layouts of its own:
1. codmp_xboxf.xbe to C in <work>/bro/mp, with its own seeds and no stand-ins yet; kept in its own lift cache.
2. tools/bro_decomp/mp_tree.py turns the port's campaign sources and tables into multiplayer's addresses (the tables
   in bro/config/mp) and makes the C call the stand-ins.
3. CMake with BRO_MP, for Linux and Windows as the campaign was.
The tables belong to one disc's program (KNOWN_MP): other discs get the campaign alone, and the log says so. If
anything here fails, the campaign stays installed and the log says what went wrong."""
from __future__ import annotations

import hashlib
import threading
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from . import bro, bro_windows, common, disc_programs
from .common import Cancelled, Install, Log, Runner, SetupError
from .xiso import XisoImage

XBE = "codmp_xboxf.xbe"
PROGRAM = "bromp"
# The multiplayer programs the tables in bro/config/mp were made from, by MD5
KNOWN_MP: Dict[str, str] = {
    "ed0650ab9ba646b4db0fdfde7e536fbb": "Collector's Edition (World)",
    "4604e02a439b09f88ad3bfcd6592b155": "World",
    "5335ae7f8ba9a739307064846f09b31a": "Europe (French, Spanish, Italian)",
    "9b0a8794817d3b6eb38d6f5c717364ff": "Germany",
}
# The port's tables name the Collector's Edition's addresses. The World disc's program has the same code at the same
# places (two small blocks of variables moved, none of them named by the port). The European and German discs share
# one other build of that code: its table says where each part went (tools/bro_decomp/mp_move.py).
MOVES: Dict[str, str] = {
    "5335ae7f8ba9a739307064846f09b31a": "moves_europe.tsv",
    "9b0a8794817d3b6eb38d6f5c717364ff": "moves_europe.tsv",
}


class MpLayout(bro.Layout):
    """codmp_xboxf.xbe's recompile: bro.Layout with a work folder, inputs and cache of its own."""

    @property
    def program(self) -> str:
        return PROGRAM

    @property
    def title(self) -> str:
        return "Big Red One MP"

    @property
    def exe(self) -> Path:
        return self.out / "bin" / common.exe_name(PROGRAM)

    @property
    def exe_windows(self) -> Path:
        return self.out / "bin" / (PROGRAM + ".exe")

    @property
    def xbe(self) -> Path:
        return self.work / "game_files" / XBE

    @property
    def analysis_json(self) -> Path:
        return self.xbe.with_name(self.xbe.stem + "_analysis.json")

    @property
    def has_level_scripts(self) -> bool:
        return False

    @property
    def changed_constants(self) -> Tuple[int, ...]:
        return (0x003D4D24,)        # the same value in codmp_xboxf.xbe

    @property
    def lift_cache(self) -> Path:
        return self.tools / "lift-cache" / "bro-mp"

    @property
    def seeds(self) -> Path:
        return self.repo / "bro" / "config" / "mp" / "seed_functions.json"

    @property
    def stand_ins(self) -> Path:
        """An empty table: mp_gen.py names the stand-ins after the lift."""
        return self.repo / "bro" / "config" / "mp" / "lift_stand_ins.tsv"


class MovedMpLayout(MpLayout):
    """The recompile of a disc whose code lies elsewhere (MOVES): the seeds are that disc's, made in the work folder."""

    @property
    def seeds(self) -> Path:
        return self.work / "seeds_of_this_disc.json"


class MpBuildLayout(MpLayout):
    """The compile: the translated sources and the C that calls the stand-ins (mp_tree.py's output)."""

    @property
    def port(self) -> Path:
        return self.work / "port"

    @property
    def bro_src(self) -> Path:
        return self.port / "tree" / "bro"

    @property
    def gen(self) -> Path:
        return self.port / "gen"

    @property
    def cmake_extra(self) -> List[str]:
        sodium = self.tools / "bro-libsodium" / bro_windows.DOWNLOADS["bro-libsodium"].folder
        return ["-DBRO_MP=ON", f"-DLIBSODIUM_SOURCE_DIR={sodium.as_posix()}"]


def layouts(lay: bro.Layout):
    args = (lay.repo, lay.out, lay.work / "mp", lay.tools)
    return MpLayout(*args), MpBuildLayout(*args)


def downloads(tools: Path) -> List[Install]:
    """For the build's one approval list."""
    if bro_windows.have_download(tools, "bro-libsodium"):
        return []
    return [bro_windows.download_install("bro-libsodium", tools)]


def read_program(disc) -> Optional[bytes]:
    """codmp_xboxf.xbe as the disc has it; None when it isn't there."""
    if disc.kind == "iso":
        with XisoImage(disc.path) as img:
            try:
                return img.read(XBE)
            except (KeyError, FileNotFoundError, SetupError):
                return None
    for p in Path(disc.path).iterdir():
        if p.is_file() and p.name.lower() == XBE:
            return p.read_bytes()
    return None


def build_and_install(o, lay: bro.Layout, disc, tools, py: Path, runner: Runner, log: Log,
                      cancel: threading.Event) -> bool:
    """bromp beside bro in <output>/bro/bin; True when it is there. Never fails the campaign's build."""
    data = read_program(disc)
    if data is None:
        log.warn(f"Multiplayer wasn't built: this disc has no {XBE}.")
        return False
    md5 = hashlib.md5(data).hexdigest()
    if md5 not in KNOWN_MP:
        log.warn("Multiplayer wasn't built: so far it works only with the " + " and ".join(KNOWN_MP.values())
                 + " disc. The campaign isn't affected.")
        return False
    try:
        _build(o, lay, data, md5, tools, py, runner, log, cancel)
        return True
    except Cancelled:
        raise
    except Exception as e:  # noqa: BLE001 - the recompiler, the compiler: the campaign is installed all the same
        log.warn(f"Multiplayer wasn't built: {e} The campaign isn't affected.")
        return False


def _build(o, lay: bro.Layout, data: bytes, md5: str, tools, py: Path, runner: Runner, log: Log,
           cancel: threading.Event) -> None:
    lift, port = layouts(lay)
    log.step("Building multiplayer")
    moves = lay.repo / "bro" / "config" / "mp" / MOVES[md5] if md5 in MOVES else None
    decomp = lay.repo / "tools" / "bro_decomp"
    if moves:
        own_seeds = lift.seeds
        lift = MovedMpLayout(lift.repo, lift.out, lift.work, lift.tools)
        lift.work.mkdir(parents=True, exist_ok=True)
        runner.run([bro_windows.console_python(), "-I", decomp / "mp_move.py", "--moves", moves,
                    "--seeds", own_seeds, lift.seeds])
    bro_windows.fetch("bro-libsodium", lay.tools, log, cancel)
    lift.xbe.parent.mkdir(parents=True, exist_ok=True)
    lift.xbe.write_bytes(data)
    if not (common.read_json(lift.source_stamp) == bro.source_key(lift) and (lift.xboxrecomp / ".git").exists()):
        bro.prepare_xboxrecomp(lift, tools.git, runner, log)
    keys = bro.step_keys(bro.lift_inputs(lift, py, md5, runner), lift)
    cache = bro.LiftCache(lift.lift_cache, log, "Big Red One's multiplayer")
    if o.clear_lift_cache:
        cache.clear()
    bro.restore_lift(lift, keys, md5, cache, log)
    ran = bro.recompile(lift, py, md5, runner, log, on_step=lambda what, frac: log.progress(frac, what),
                        keys=keys, keep_gen=not o.cleanup)
    bro.keep_lift(cache, lift, md5, keys, ran, bro.recompile_key(lift, md5), cancel, log)
    disc_programs.record(PROGRAM, lift.gen, lift.xbe)   # [portable-1221] 2026-12-22 (mp_gen.py takes it along)

    runner.run([bro_windows.console_python(), "-I", decomp / "mp_tree.py",
                "--project", lay.repo, "--sp-funcs", lay.gen / "recomp_funcs.h", "--mp-gen", lift.gen,
                "--out", port.port] + (["--moves", moves] if moves else []))
    exe, exe_windows = bro._build_all(o, port, tools, runner, log, cancel, None)

    manifest = common.read_json(lay.manifest)
    manifest = manifest if isinstance(manifest, dict) else {}
    for made, dest, key, runs in ((exe, port.exe, "mp_exe_linux", True),
                                  (exe_windows, port.exe_windows, "mp_exe_windows", False)):
        if made is not None:
            bro._place(made, dest, runs)
            manifest[key] = dest.relative_to(lay.out).as_posix()
    common.write_json(lay.manifest, manifest)
    log.info("Multiplayer is in the game: choose Multiplayer in the main menu.")
