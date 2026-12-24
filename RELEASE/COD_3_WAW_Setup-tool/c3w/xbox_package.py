"""[pkg-1215] 2026-12-15 The original Xbox games' finished folders (Big Red One's <output>/bro, Finest Hour's
<output>/fh) as the player picked: the Linux version as one AppImage or the plain bin/ folder, the Windows version's
.exe files, each with a picture from the player's own disc as its icon (XboxGame.icon_pictures says which one;
packaging.py, which Call of Duty 3 and the Xbox 360 ports use too).

Owner 2026-12-15 20:21 UTC: "each game we decomp will need exe, appimage, or bin options. Please be careful and make
sure each game can be play independent of having another game."; 20:22 "when ripping the discs use the box art as
the icon." "for appimages and exes".

The folder stays the game's one place: game/ (the disc's files), saves/, logs/, the settings file (bro.toml,
fh.toml), play.sh and play.bat. The AppImage sits in it and its AppRun points the program at that folder: the
settings file by its variable (BRO_SETTINGS, FH_SETTINGS; the programs otherwise look beside themselves, which inside
the image is read-only), and game/ and saves/ as the arguments when none are given. Every program of the game is in
the one image (Big Red One's campaign starts multiplayer, bromp, from beside itself). Plain logic, no Tk."""
from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, List, Optional, Sequence

from . import binaries, common, deps, packaging
from .common import IS_WINDOWS, Install, Log, Runner

DB_FILES = ("gamecontrollerdb.txt", "gamecontrollerdb-LICENSE.txt")   # controller_db.FILES' names, beside the programs


@dataclass(frozen=True)
class XboxGame:
    """What differs between the two games."""
    app_id: str               # "bro": the icon's and the .desktop file's name
    title: str                # "Call of Duty 2: Big Red One (recomp)"
    image_name: str           # "BigRedOne-x86_64.AppImage"
    programs: Sequence[str]   # ("bro", "bromp"): the first is the one started
    settings_env: str         # "BRO_SETTINGS"
    settings_file: str        # "bro.toml"
    env_defaults: Sequence[tuple] = ()   # (("BRO_VK", "1"),): set when the player hasn't set them, as play.sh does
    manifest_keys: Sequence[str] = ("exe_linux",)   # the manifest's Linux program entries (Big Red One: mp_exe_linux)
    # Which of the disc's pictures is the game's icon: the first of these that the disc has.
    icon_pictures: Sequence[packaging.XboxDiscPicture] = (packaging.XBOX_TITLE_PICTURE,)

    def spec(self) -> packaging.AppImageSpec:
        lines = [f'export {self.settings_env}="${{{self.settings_env}:-$ROOT/{self.settings_file}}}"']
        lines += [f'{k}="${{{k}:-{v}}}"; export {k}' for k, v in self.env_defaults]
        lines.append('mkdir -p "$ROOT/saves" "$ROOT/logs"')
        return packaging.AppImageSpec(self.image_name, self.app_id, self.title, list(self.programs),
                                      prelude="\n".join(lines), default_args='"$ROOT/game" "$ROOT/saves"')

    def launcher(self, comment: str) -> str:
        """play.sh for the AppImage: the same start as the bin/ one (game/ and saves/ here)."""
        return ("#!/bin/sh\n" + comment +
                'here=$(cd "$(dirname "$0")" && pwd)\n'
                + packaging.appimage_start_sh() +
                f'start_appimage "$here/{self.image_name}" "$here/game" "$here/saves" "$@"\n')


# Big Red One's icon is its disc's save picture, the soldier's face. Its title picture is a red "1" on a badge, which
# reads as "Call of Duty 1": the owner, 2026-12-22, "bro doesn't have the correct image." and, shown the disc's two
# pictures, "the middle one." (the save picture). A disc without a save picture gets its title picture.
BRO = XboxGame("bro", "Call of Duty 2: Big Red One (recomp)", "BigRedOne-x86_64.AppImage", ("bro", "bromp"),
               "BRO_SETTINGS", "bro.toml", (("BRO_VK", "1"),), ("exe_linux", "mp_exe_linux"),
               (packaging.XBOX_SAVE_PICTURE, packaging.XBOX_TITLE_PICTURE))
FH = XboxGame("fh", "Call of Duty: Finest Hour (recomp)", "FinestHour-x86_64.AppImage", ("fh",),
              "FH_SETTINGS", "fh.toml", (("RECOMP_GUEST_LOCK", "1"),))


def downloads(tools: Path, appimage: bool) -> List[Install]:
    """appimagetool for the approval list, when the AppImage is wanted on Linux and it isn't in tools/ yet."""
    if IS_WINDOWS or not appimage or deps._portable_ok(tools, "appimagetool"):
        return []
    return [deps.tool_install("appimagetool", tools)]


def icon_png(xbes: Sequence[Path], pictures: Sequence[packaging.XboxDiscPicture], log: Log) -> bytes:
    """The game's icon from the disc: the first of `pictures` that reads, taken from a program's own section
    (default.xbe), else from the same picture as a file beside that program; else the setup tool's own icon."""
    for picture in pictures:
        for xbe in xbes:
            png = packaging.TitleArt.from_xbe(xbe, picture) if Path(xbe).is_file() else None
            source = Path(xbe)
            if not png:
                source = _file_beside(Path(xbe), picture.file_name)
                png = packaging.TitleArt.from_xbx(source) if source else None
            if png:
                log.info(f"Icon: the disc's own {picture.name} ({source.name}).")
                return png
    names = " or ".join(picture.name for picture in pictures)
    log.warn(f"The disc has no {names} that reads; the setup tool's own icon is used.")
    from .pipeline import make_icon_png   # (here: pipeline imports a lot; only needed in this case)
    return make_icon_png()


def _file_beside(xbe: Path, file_name: str) -> Optional[Path]:
    """The disc file named `file_name` in the program's folder, whatever its case (an Xbox disc doesn't tell
    capitals apart, a Linux folder does), or None."""
    try:
        return next((f for f in sorted(xbe.parent.iterdir()) if f.name.lower() == file_name and f.is_file()), None)
    except OSError:
        return None


class XboxPackager:
    """Finishes one game's folder after its install (and, for Big Red One, multiplayer's)."""

    def __init__(self, game: XboxGame, out: Path, tools: Path, work: Path, runner: Runner, log: Log,
                 cancel, xbes: Sequence[Path]):
        self.game, self.out, self.tools, self.work = game, Path(out), Path(tools), Path(work)
        self.runner, self.log, self.cancel = runner, log, cancel
        self.xbes = list(xbes)
        self._png: Optional[bytes] = None

    @property
    def png(self) -> bytes:
        if self._png is None:
            self._png = icon_png(self.xbes, self.game.icon_pictures, self.log)
        return self._png

    @property
    def bindir(self) -> Path:
        return self.out / "bin"

    @property
    def image(self) -> Path:
        return self.out / self.game.image_name

    def finish(self, appimage: bool, launcher_comment: str) -> None:
        self._brand_windows()
        packaging.write_icon_files(self.out, self.game.app_id, self.png)
        if IS_WINDOWS:
            return
        linux = [self.bindir / p for p in self.game.programs if (self.bindir / p).is_file()]
        if not linux:
            return
        if appimage and self._make_image(linux):
            self._after_image(linux, launcher_comment)
            return
        packaging.write_window_icon(self.bindir, self.png)
        if self.image.is_file() and not self.image.is_symlink():
            self.image.unlink()   # a plain bin/ folder this time: nothing starts an older game
            packaging.UnpackedAppImage(self.image).remove()   # nor the copy a PC without FUSE unpacked from it
            self.log.info(f"Removed the AppImage an earlier build made ({self.image.name}): this build's bin/ folder "
                          "replaces it.")

    def _brand_windows(self) -> None:
        exes = [self.bindir / (p + ".exe") for p in self.game.programs if (self.bindir / (p + ".exe")).is_file()]
        if exes:
            with_icon = packaging.brand_windows_programs(exes, self.png, self.log.warn)
            if with_icon:
                self.log.info(f"Icon set on {', '.join(e.name for e in with_icon)}.")

    def _make_image(self, linux: List[Path]) -> bool:
        tool = deps.find_appimagetool(self.tools, self.runner, self.log, self.cancel)
        if not tool:
            self.log.warn("No appimagetool: the Linux version stays a plain bin/ folder.")
            return False
        files = linux + [self.bindir / n for n in DB_FILES if (self.bindir / n).is_file()]
        self.work.mkdir(parents=True, exist_ok=True)
        maker = packaging.AppImageMaker(tool, self.work, self.runner.run, self.log.warn, binaries.elf_section_end)
        if not maker.make(self.game.spec(), files, self.png, self.image):
            self.log.warn("The Linux version stays a plain bin/ folder.")
            return False
        return True

    def _after_image(self, linux: List[Path], launcher_comment: str) -> None:
        for f in linux + [self.bindir / packaging.WINDOW_ICON_NAME]:   # the AppImage holds its own copies
            f.unlink(missing_ok=True)
        if not any(self.bindir.glob("*.exe")):   # the Windows version isn't there: nothing else needs bin/
            for n in DB_FILES:
                (self.bindir / n).unlink(missing_ok=True)
            try:
                self.bindir.rmdir()
            except OSError:
                pass
        launcher = self.out / "play.sh"
        launcher.write_text(self.game.launcher(launcher_comment), encoding="utf-8")
        launcher.chmod(0o755)
        manifest_path = self.out / f"{self.game.app_id}.json"
        m = common.read_json(manifest_path)
        m = m if isinstance(m, dict) else {}
        for key in self.game.manifest_keys:
            if key in m or key == "exe_linux":
                m[key] = self.image.name
        common.write_json(manifest_path, m)
        self.log.info(f"Linux version: one AppImage, {self.image} (its programs: "
                      f"{', '.join(f.name for f in linux)}); play.sh starts it.")


def comment_lines(launcher_text: str) -> str:
    """The comment lines of a bin/ play.sh (after its #! line), for the AppImage's play.sh."""
    return "".join(line + "\n" for line in launcher_text.splitlines()[1:] if line.startswith("#"))


__all__ = ["XboxGame", "BRO", "FH", "XboxPackager", "downloads", "icon_png", "comment_lines"]
