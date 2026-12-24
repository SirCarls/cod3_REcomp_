"""Keeps the project folder portable: it can be moved, renamed or copied to another drive and still work, and what
the build downloads stays inside it (owner, 2026-12-21; the standard is docs/PORTABLE.md).

ProjectPaths writes the paths in the saved settings relative to the project folder.
BuildCaches points the caches of other people's tools (cargo, pip, ccache, sccache) into the work folder, and on
Windows the temporary folder they work in too.
"""
from __future__ import annotations

import contextlib
import os
import re
import shutil
import tempfile
from pathlib import Path, PurePosixPath, PureWindowsPath
from typing import Dict, Iterable, Iterator, Optional

from . import common


class ProjectPaths:
    """Paths inside one project folder, as they are kept in a file: relative, with forward slashes, so the same file
    works after a move and on Linux and Windows alike. Paths elsewhere stay absolute."""

    def __init__(self, project: Optional[Path] = None) -> None:
        self.project = Path(project) if project is not None else common.project_dir()

    def relative(self, value: str) -> Optional[str]:
        """An absolute path inside the project folder as a relative one; None for a path elsewhere."""
        if not value.strip():
            return ""
        path = Path(value)
        if not path.is_absolute():
            return None
        # As written first: a link inside the project (input/disc.iso pointing at another drive) is still ours.
        if ".." not in path.parts:
            try:
                return path.relative_to(self.project).as_posix()
            except ValueError:
                pass
        try:
            return common.resolved(path).relative_to(common.resolved(self.project)).as_posix()
        except ValueError:
            return None

    def absolute(self, value: str) -> Optional[str]:
        """A saved path as one to use now. None for one that means nothing here: a relative path leading out of the
        project folder, or an absolute path written on another kind of system."""
        if not value.strip():
            return ""
        if common.foreign_path(value):
            return None
        if Path(value).is_absolute() or PureWindowsPath(value).is_absolute() or PurePosixPath(value).is_absolute():
            return value
        parts = [part for part in re.split(r"[\\/]+", value) if part not in ("", ".")]
        if ".." in parts or re.match(r"^[A-Za-z]:", value):
            return None
        return str(self.project.joinpath(*parts))

    def for_saving(self, settings: dict, keys: Iterable[str]) -> dict:
        """The settings with every path inside the project folder made relative."""
        return self._convert(settings, keys, self.relative)

    def after_loading(self, settings: dict, keys: Iterable[str]) -> dict:
        """The settings with every relative path made absolute, in the folder the project is in now."""
        return self._convert(settings, keys, self.absolute)

    @staticmethod
    def _convert(settings: dict, keys: Iterable[str], convert) -> dict:
        """Applies convert to the paths (and lists of paths) under keys; one it has no answer for stays as it is."""
        def one(value):
            changed = convert(value) if isinstance(value, str) else None
            return value if changed is None else changed

        out = dict(settings)
        for key in keys:
            if key in out:
                out[key] = [one(v) for v in out[key]] if isinstance(out[key], list) else one(out[key])
        return out


CACHE_VARIABLES = ("CARGO_HOME", "CCACHE_DIR", "SCCACHE_DIR", "PIP_CACHE_DIR")
# What the user set themselves before the setup tool started: read here once, because use() below sets the same names.
CHOSEN_BY_USER = {name: os.environ[name] for name in CACHE_VARIABLES if os.environ.get(name)}


class BuildCaches:
    """Where the tools a build runs keep what they download or cache: inside the downloaded tools' folder instead of
    the user's home folder. A folder the user chose with one of CACHE_VARIABLES stays their choice: it can hold what
    the build needs, such as cargo's settings for a company mirror or for libraries kept for offline builds."""

    def __init__(self, tools_dir: Path) -> None:
        self.tools_dir = Path(tools_dir)

    def environment(self) -> Dict[str, str]:
        caches = self.tools_dir / "caches"
        inside_project = {
            "CARGO_HOME": str(self.tools_dir / "rust" / "cargo"),   # also where the tool's own Rust is installed
            "CCACHE_DIR": str(caches / "ccache"),
            "SCCACHE_DIR": str(caches / "sccache"),
            "PIP_CACHE_DIR": str(caches / "pip"),
        }
        return {**inside_project, **CHOSEN_BY_USER}

    def use(self) -> None:
        """For every program started from now on."""
        os.environ.update(self.environment())

    @property
    def temp_folder(self) -> Path:
        return self.tools_dir / "caches" / "temp"

    @contextlib.contextmanager
    def during_build(self) -> Iterator[None]:
        """use(), and on Windows a temporary folder of the build's own until the build ends. Windows keeps the usual
        one in the user's profile, so everything a compiler sets down for a moment (several GB over a build) went to
        the drive Windows is on. Linux' /tmp is made for that and stays."""
        self.use()
        if not common.IS_WINDOWS:
            yield
            return
        usual = {name: os.environ.get(name) for name in ("TEMP", "TMP")}
        self.temp_folder.mkdir(parents=True, exist_ok=True)
        self._set_temp(dict.fromkeys(usual, str(self.temp_folder)))
        try:
            yield
        finally:
            self._set_temp(usual)
            self.empty_temp()

    @staticmethod
    def _set_temp(folders: Dict[str, Optional[str]]) -> None:
        for name, folder in folders.items():
            if folder is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = folder
        tempfile.tempdir = None   # Python remembers its first answer; it is to look again

    def empty_temp(self) -> None:
        """What compilers that were stopped left behind. A file still in use stays."""
        for left in self.temp_folder.iterdir() if self.temp_folder.is_dir() else ():
            if left.is_dir() and not left.is_symlink():
                shutil.rmtree(left, ignore_errors=True)
            else:
                try:
                    left.unlink()
                except OSError:
                    pass
