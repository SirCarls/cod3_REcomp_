"""The user texture pack: the player's own pictures for chosen textures.

The owner (2026-10-10): every swastika and other Nazi insignia texture should
be replaceable with a picture the user supplies, with clear format rules, no
confusion in multiplayer and no way to exploit it. lists/insignia_textures.txt
lists the insignia textures found (names, keys, sizes, what they show);
docs/TEXTURE_REPLACEMENT.md has the rules for the pictures.

How it works:
- The player saves PNGs named like the ripped pictures they replace
  (data/cod3/textures/<file>.png) in <output>/data/cod3/user_textures_png/.
- "Build texture pack" (Textures page), or the build's step after the HD
  texture pack, runs `rip cod3-user-pack` (first making or taking back the
  built-in censor's pictures for its saved choice, c3w/censor_builtin.py
  [acct2-decomp]): it checks every PNG (8-bit RGBA,
  RGB or gray, the original's aspect ratio, sides multiples of 4 for the
  compressed formats, at most 8192, never more see-through than the
  original) and writes <output>/data/cod3/user_textures/ (DDS files and
  index.tsv, the HD pack's layout), then checks the result with the game's
  own rules. Pictures that break a rule are skipped with the reason.
- The game reads that pack after the HD pack, so a texture in both comes
  from it (recomp/src/game/hd_textures.h); in a multiplayer match only the
  world insignia on the game's own list are replaced.

Everything is local work with the ripper already built: nothing is
downloaded, so no approval is asked.
"""
from __future__ import annotations

import hashlib  # [setup-layout] 2026-12-01 the stamp's digests (mark_built)
import os
import re
import shutil
import time  # [rexglue-native-settings] 2026-11-11 the built stamp (mark_built)
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, List, Optional, Tuple

from .common import Cancelled, Log, Runner, SetupError

# Next to the ripper's "textures" folder, in <output>/data/cod3/.
PNG_DIR_NAME = "user_textures_png"
PACK_NAME = "user_textures"
PACK_INDEX = "index.tsv"
LIST_NAME = "insignia_textures.txt"
# [rexglue-native-settings] 2026-11-11 (owner 07:33 "insignia censoring doesn't work"): the built-in censor's choice
# and the player's own pictures reach the game only through this pack, and only "Build texture pack" or a full build
# made it, so ticking the censor box and pressing Play changed nothing in the game. Play now asks pack_out_of_date()
# and builds the pack first. build() writes this stamp in <output>/data/cod3/ each time it has run, so a build that
# leaves index.tsv as it was (the ripper rewrites it only when it changes) still counts as up to date.
BUILT_STAMP = ".user_textures_built"
# [acct2-main] 2026-11-28 (owner 12:00 "check for flaws with building and censoring"): one build of the pack at a
# time, in this window and across windows and the command line (build_lock). Two builds at once wrote the same DDS
# files and index.tsv together: "Build texture pack" and Play's own build ran as background work that the busy
# checks didn't see, and a full build's step ran beside either.
LOCK_NAME = ".user_textures.lock"
LOCK_WAIT = 30 * 60      # seconds a build waits for another one before it gives up


def list_path(tool_root: Path) -> Path:
    """The insignia list shipped with the setup tool."""
    return tool_root / "lists" / LIST_NAME


@dataclass
class Insignia:
    file: str
    key: str
    width: int
    height: int
    format: str
    sizes: str
    alpha: str
    multiplayer: bool
    kind: str
    shows: str
    where: str


def parse_list(text: str) -> List[Insignia]:
    """The rows of insignia_textures.txt (tab-separated, # comments).
    Malformed rows are skipped."""
    rows = []
    for line in text.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        cols = line.rstrip("\r").split("\t")
        if len(cols) < 11 or not re.fullmatch(r"[0-9a-f]{16}", cols[1]):
            continue
        try:
            width, height = int(cols[2]), int(cols[3])
        except ValueError:
            continue
        rows.append(Insignia(cols[0], cols[1], width, height, cols[4], cols[5], cols[6],
                             cols[7].strip().lower() == "yes", cols[8], cols[9], cols[10]))
    return rows


def read_list(tool_root: Path) -> List[Insignia]:
    try:
        return parse_list(list_path(tool_root).read_text(encoding="utf-8"))
    except OSError:
        return []


def png_dir(data_dir: Path) -> Path:
    """<output>/data/cod3/user_textures_png: where the player's PNGs go."""
    return data_dir / PNG_DIR_NAME


def pack_dir(data_dir: Path) -> Path:
    """<output>/data/cod3/user_textures: the pack the game reads."""
    return data_dir / PACK_NAME


def user_pictures(data_dir: Path) -> List[Path]:
    """The PNGs the player has put in the folder (any case of .png)."""
    folder = png_dir(data_dir)
    if not folder.is_dir():
        return []
    return sorted(p for p in folder.iterdir() if p.suffix.lower() == ".png" and p.is_file())


def replaced_names(data_dir: Path) -> set:
    """The picture names the player replaces: the HD pack's upscaler leaves
    those alone (the user pack wins in the game anyway)."""
    from . import censor_builtin  # [acct2-decomp] the built-in censor's pictures are painted from the HD copies
    return {p.stem for p in user_pictures(data_dir)} - censor_builtin.made_names(data_dir)


def prepare_folder(data_dir: Path, tool_root: Path) -> Path:
    """Makes the PNG folder and puts a copy of the insignia list in it, so the
    names to use are at hand. Returns the folder."""
    folder = png_dir(data_dir)
    folder.mkdir(parents=True, exist_ok=True)
    source = list_path(tool_root)
    target = folder / LIST_NAME
    try:
        if source.is_file() and (not target.is_file() or target.read_bytes() != source.read_bytes()):
            shutil.copyfile(source, target)
    except OSError:
        pass
    return folder


def pack_keys(data_dir: Path) -> int:
    """How many texture keys the built pack serves (0: no pack)."""
    try:
        text = (pack_dir(data_dir) / PACK_INDEX).read_text(encoding="utf-8", errors="replace")
    except OSError:
        return 0
    return sum(1 for line in text.splitlines() if line and not line.startswith("#"))


def _digest(value) -> str:
    """[setup-layout] 2026-12-01 a short digest of what a build was made from (_inputs' parts)."""
    return hashlib.sha1(repr(value).encode("utf-8", "surrogateescape")).hexdigest()[:16]


def mark_built(data_dir: Path, keys: Optional[int] = None, inputs: Optional[Tuple] = None) -> None:
    """[rexglue-native-settings] 2026-11-11 Notes that the pack was just built (BUILT_STAMP), so pack_out_of_date()
    knows the choices made before now are in it. The game compares the stamp's time with censor_builtin.json's
    (recomp/src/game/hd_textures.cpp CensorNewerThanPack), so it is written at the end of every build.

    [setup-layout] 2026-12-01 (owner 2026-12-01 "make sure our censoring logic works right and actually loads the
    textures. Test for severe edge cases"): the stamp also holds how many keys the pack got and digests of the choice
    and of the pictures it was made from (`inputs`, _inputs()). The times alone missed a choice saved within the
    file system's time step of a build (FAT and exFAT keep 2 s), and a pack deleted or left half written after its
    build still counted as up to date, so the game started with the insignia as the game has them."""
    lines = [time.strftime("%Y-%m-%d %H:%M:%S")]
    if keys is not None:
        lines.append(f"keys\t{int(keys)}")
    if inputs is not None:
        lines += [f"choice\t{_digest(inputs[0])}", f"pictures\t{_digest(inputs[1])}"]
    try:
        path = Path(data_dir) / BUILT_STAMP
        tmp = path.with_name(path.name + ".part")
        tmp.write_text("\n".join(lines) + "\n", encoding="utf-8")
        os.replace(tmp, path)
    except OSError:
        pass   # then Play builds the pack again next time: slower, never wrong


def _read_stamp(data_dir: Path) -> dict:
    """[setup-layout] 2026-12-01 BUILT_STAMP's "name<TAB>value" lines (an older tool's stamp has none)."""
    out = {}
    try:
        text = (Path(data_dir) / BUILT_STAMP).read_text(encoding="utf-8", errors="replace")
    except OSError:
        return out
    for line in text.splitlines()[:16]:
        name, _, value = line.partition("\t")
        if value:
            out[name] = value.strip()
    return out


def pack_problem(data_dir: Path, keys_built: Optional[int] = None) -> Optional[str]:
    """[setup-layout] 2026-12-01 Why the pack on disk isn't the one the last build made, or None: its index names a
    DDS that isn't there (or is empty: a copy or a disk cut short), it has another number of keys than the build
    wrote, or it is gone while that build made one. The game skips a key whose file it can't read, so the texture
    would show as the game has it."""
    pack = pack_dir(Path(data_dir))
    index = pack / PACK_INDEX
    try:
        text = index.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return "the texture pack is missing" if keys_built else None
    except OSError as e:
        return f"the texture pack can't be read ({e.strerror or e})"
    missing = 0
    for line in text.splitlines():
        if not line or line.startswith("#"):
            continue
        name = line.rsplit("\t", 1)[-1].strip()
        try:
            if not name or (pack / name).stat().st_size == 0:
                missing += 1
        except OSError:
            missing += 1
    if missing:
        return f"the texture pack is incomplete ({missing} file(s) missing or empty)"
    if keys_built is not None and pack_keys(Path(data_dir)) != keys_built:
        return "the texture pack changed since it was built"
    return None


def pack_out_of_date(data_dir: Path) -> Optional[str]:
    """[rexglue-native-settings] 2026-11-11 Why the user texture pack should be built before the game starts, in a few
    words for the log, or None when it is up to date or there is nothing to build: the built-in censor's saved choice
    (censor_builtin.json) or the player's pictures (user_textures_png) changed after the last build, or nothing was
    built yet while one of them asks for a pack."""
    data_dir = Path(data_dir)
    from . import censor_builtin  # here: censor_builtin imports this module
    pictures = user_pictures(data_dir)
    try:
        stamp = (data_dir / BUILT_STAMP).stat().st_mtime
    except OSError:
        stamp = None
    if stamp is None:   # never built by this version of the tool
        if censor_builtin.load_settings(data_dir).on:
            return "the insignia censor is on and the texture pack hasn't been built for it yet"
        if pictures:
            return f"{len(pictures)} picture(s) of your own and no texture pack built for them yet"
        return None
    recorded = _read_stamp(data_dir)   # [setup-layout] 2026-12-01 see mark_built
    if "choice" in recorded and "pictures" in recorded:
        now = _inputs(data_dir)
        changed = [what for what, part, name in (("the insignia censor's choice", now[0], "choice"),
                                                 ("your own pictures", now[1], "pictures"))
                   if _digest(part) != recorded[name]]
        if changed:
            return " and ".join(changed) + " changed since the texture pack was built"
        try:
            keys_built: Optional[int] = int(recorded.get("keys", ""))
        except ValueError:
            keys_built = None
        return pack_problem(data_dir, keys_built)
    changed = []
    try:
        if censor_builtin.settings_path(data_dir).stat().st_mtime > stamp:
            changed.append("the insignia censor's choice")
    except OSError:
        pass   # no saved choice: nothing of the censor to apply
    try:
        # the folder's own time changes when a picture is added, renamed or removed
        if png_dir(data_dir).stat().st_mtime > stamp or any(p.stat().st_mtime > stamp for p in pictures):
            changed.append("your own pictures")
    except OSError:
        pass
    if changed:
        return " and ".join(changed) + " changed since the texture pack was built"
    # [setup-layout] 2026-12-01 an older tool's stamp (no key count): a pack cut short, or none while there is
    # something to pack (one build then writes a stamp with the count, so a pack of no usable pictures stays settled)
    if not (pack_dir(data_dir) / PACK_INDEX).is_file():
        return "the texture pack is missing" if pictures or censor_builtin.load_settings(data_dir).on else None
    return pack_problem(data_dir, None)


def _progress(log: Log) -> Callable[[str], None]:
    """`rip cod3-user-pack` output: "n/total" lines become progress, the rest
    (skips with their reasons, what was packed, the summary) goes to the log."""
    fraction = re.compile(r"^(\d+)/(\d+) textures$")

    def handle(line: str) -> None:
        text = line.strip()
        m = fraction.match(text)
        if m and int(m.group(2)) > 0:
            done, total = int(m.group(1)), int(m.group(2))
            log.progress(min(done / total, 1.0), f"packed {done}/{total} user textures")
        elif text:
            log.output(text)
    return handle


class build_lock:
    """[acct2-main] 2026-11-28 Held while the pack is built (data/cod3/.user_textures.lock, as c3w/update.py's
    lock: fcntl on Linux, msvcrt on Windows; the system lets it go when a program ends, so it is never left behind).
    A second build waits for the first, then builds again with what changed meanwhile."""

    def __init__(self, data_dir: Path, log: Optional[Log] = None, cancel=None, wait: float = LOCK_WAIT):
        self.path = Path(data_dir) / LOCK_NAME
        self.log, self.cancel, self.wait = log, cancel, wait
        self.f = None

    def _try(self) -> bool:
        try:
            if os.name == "nt":
                import msvcrt
                self.f.seek(0)
                msvcrt.locking(self.f.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
            return True
        except OSError:
            return False

    def __enter__(self) -> "build_lock":
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.f = open(self.path, "a+b")
        deadline, said = time.monotonic() + self.wait, False
        while not self._try():
            if self.cancel is not None and self.cancel.is_set():
                self.f.close()
                raise Cancelled()
            if time.monotonic() >= deadline:
                self.f.close()
                raise SetupError("Another build of the user texture pack didn't finish (Textures page, Play or the "
                                 "command line): try again when it is done.")
            if not said and self.log is not None:
                self.log.info("Waiting for the other build of the user texture pack to finish...")
                said = True
            time.sleep(0.2)
        return self

    def __exit__(self, *exc) -> None:
        try:
            if os.name == "nt":
                import msvcrt
                self.f.seek(0)
                msvcrt.locking(self.f.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.f.fileno(), fcntl.LOCK_UN)
        except OSError:
            pass
        finally:
            self.f.close()


def build_running(data_dir: Path) -> bool:
    """[acct2-main] 2026-11-28 Whether a build of the pack holds its lock now (this window's or another program's):
    Play then waits for it and builds again, instead of starting the game on a pack being written."""
    path = Path(data_dir) / LOCK_NAME
    if not path.is_file():
        return False
    probe = build_lock(data_dir, wait=0)
    try:
        probe.f = open(path, "a+b")
    except OSError:
        return False
    if probe._try():
        probe.__exit__()
        return False
    probe.f.close()
    return True


def _inputs(data_dir: Path) -> Tuple:
    """[acct2-main] 2026-11-28 What a build is made from, to see whether it changed while the build ran: the censor's
    choice (its text: a small file, and a coarse file system keeps the same time for two saves) and each picture's
    name, time and size."""
    from . import censor_builtin
    try:
        choice = censor_builtin.settings_path(data_dir).read_bytes()
    except OSError:
        choice = None
    pictures = []
    for p in user_pictures(data_dir):
        try:
            st = p.stat()
            pictures.append((p.name, st.st_mtime_ns, st.st_size))
        except OSError:
            pictures.append((p.name, None, None))
    return choice, tuple(pictures)


def _mark_built_unless_changed(data_dir: Path, before: Tuple, log: Log, keys: Optional[int] = None) -> None:
    """[acct2-main] 2026-11-28 mark_built, unless the censor's choice or a picture changed while the pack was built:
    the stamp is written at the end, so before this such a change counted as built and Play never built it."""
    if _inputs(data_dir) != before:
        log.warn("The insignia censor's choice or your pictures changed while the texture pack was being built: the "
                 "pack has the earlier ones, so the next Play (or Build texture pack) builds it again.")
        return
    mark_built(data_dir, keys, before)   # [setup-layout] 2026-12-01 with the keys and what it was made from


def build(rip: Path, data_dir: Path, tool_root: Path, jobs: int, runner: Runner, log: Log) -> int:
    """Builds data/cod3/user_textures from the PNGs in user_textures_png
    (`rip cod3-user-pack`). Returns the number of keys in the pack (0 = no
    pack). Raises SetupError when it can't run."""
    textures = data_dir / "textures"
    if not (textures / "hd_keys.tsv").is_file():
        raise SetupError(f"No ripped textures with hd_keys.tsv in {textures}: build (rip the game) first.")
    try:
        with build_lock(data_dir, log, getattr(runner, "cancel", None)):   # [acct2-main] 2026-11-28
            return _build(rip, Path(data_dir), tool_root, jobs, runner, log)
    except PermissionError as e:
        # [setup-layout] 2026-12-01 a read-only game folder (a copy from a disc, a locked share): said plainly; the
        # game keeps the pack it has
        raise SetupError(f"The game's folder can't be written ({e.filename or data_dir}): the texture pack wasn't "
                         "built, and the game keeps the one it has. Make the folder writable, then build it "
                         "again.") from e


def _build(rip: Path, data_dir: Path, tool_root: Path, jobs: int, runner: Runner, log: Log) -> int:
    """build(), with the lock held."""
    textures = data_dir / "textures"
    folder = prepare_folder(data_dir, tool_root)
    choice_before = _inputs(data_dir)[0]   # [acct2-main] 2026-11-28 the choice refresh() reads
    from . import censor_builtin  # [acct2-decomp] the built-in censor's pictures, made or taken back first
    # [setup-layout] 2026-12-07 (review round 2) Whether the censor's pictures match the saved choice. When they
    # don't (refresh failed, or the choice file is damaged and refresh left the pictures alone), the pack is still
    # built from what is there, but it isn't stamped as built, so the next Play tries again instead of taking a pack
    # without the censor pictures as current.
    censor_current = True
    try:
        censor_builtin.refresh(data_dir, tool_root, log, getattr(runner, "cancel", None))
    except (SetupError, OSError) as e:
        log.warn(f"The built-in censor's pictures weren't updated: {e}")
        censor_current = False
    if censor_builtin.settings_problem(data_dir):
        censor_current = False   # refresh said why
    # [acct2-main] 2026-11-28 the pictures as the ripper gets them (refresh's own are in), the choice as refresh had it
    before = (choice_before, _inputs(data_dir)[1])
    pictures = user_pictures(data_dir)
    pack = pack_dir(data_dir)
    cmd = [rip, "cod3-user-pack", textures, folder, pack, "--jobs", str(max(1, jobs))]
    if list_path(tool_root).is_file():
        cmd += ["--list", list_path(tool_root)]
    if not pictures and not (pack / PACK_INDEX).exists():
        log.info(f"No pictures in {folder}, so there is no user texture pack. Save PNGs named like the "
                 f"ripped textures there ({LIST_NAME} lists the insignia), then build it.")
        if censor_current:
            _mark_built_unless_changed(data_dir, before, log, 0)   # [rexglue-native-settings] nothing to pack: current
        return 0
    log.info(f"Building the user texture pack from {len(pictures)} picture(s) in {folder} into {pack}...")
    rc = runner.run(cmd, quiet=True, check=False, line_filter=_progress(log))
    if rc != 0:
        raise SetupError(f"The ripper couldn't build the user texture pack (exit code {rc}; its messages "
                         "are above). If it says the command is unknown, the ripper in tools/ is older: "
                         "build again.")
    keys = pack_keys(data_dir)
    problem = pack_problem(data_dir)   # [setup-layout] 2026-12-01 a pack the ripper left cut short isn't "built"
    if problem:
        log.warn(f"The user texture pack isn't complete: {problem}. The next Play (or Build texture pack) builds it "
                 "again.")
        return keys
    if censor_current:
        _mark_built_unless_changed(data_dir, before, log, keys)   # [rexglue-native-settings] for pack_out_of_date
    else:
        log.warn("The pack was built without up-to-date censor pictures, so the next Play (or Build texture pack) "
                 "builds it again.")
    if keys:
        log.info(f"User texture pack ready: {keys} texture(s) in {pack}. The game uses it from its next start "
                 "(it wins over the HD textures); in a multiplayer match only the world insignia are used.")
    else:
        log.info("No usable pictures, so there is no user texture pack (the reasons are above).")
    return keys


def installed_rip(output: Path, exe: str) -> Optional[Path]:
    """The ripper the build copied into <output>/tools."""
    rip = output / "tools" / exe
    return rip if rip.is_file() else None
