"""Files the user downloaded themselves and put into the input folder (owner, 2026-12-22: "Allow for the user to supply
the github zip downloads themselves within input in their setup-tool folder").

Two kinds are taken from there, before anything is asked of the internet:

- a program's release file, such as cmake-...-windows-x86_64.zip;
- a source as GitHub's "Download ZIP" gives it (c3w/source_zip.py turns it into what git needs).

They are looked for in input/ and one folder down, and recognized by their content, so a browser's "file (1).zip" is
fine. They have to be exactly the pinned file or commit, as from any other place. The files themselves are only read.
docs/DOWNLOADS.md lists the links.
"""
from __future__ import annotations

import re
import shutil
from functools import lru_cache
from pathlib import Path
from typing import List, Optional

from . import common
from .common import Log
from .pinned_files import PinnedFile, PinnedSource


@lru_cache(maxsize=None)
def _sha256_of(path: Path, size: int, changed: int) -> str:
    """Worked out once for as long as the file stays the same (size and time are part of the question)."""
    return common.sha256_file(path)


class UserDownloads:
    """The input folder, seen as one more place that files and sources can come from."""

    def __init__(self, folder: Optional[Path] = None) -> None:
        self.folder = Path(folder) if folder else common.default_input_dir()

    def find(self, file: PinnedFile) -> Optional[Path]:
        """The user's copy of exactly this file."""
        for path in self._files():
            size = path.stat().st_size
            if size == file.size or (file.size is None and path.name.startswith(Path(file.name).stem)):
                if _sha256_of(path, size, path.stat().st_mtime_ns) == file.sha256:
                    return path
        return None

    def copy_to(self, file: PinnedFile, folder: Path, log: Log) -> Optional[Path]:
        """A copy of the user's file in `folder` under the file's own name, compared again after copying; None when
        there is none."""
        own = self.find(file)
        if own is None:
            self._say_when_it_is_another_version(file, log)
            return None
        folder.mkdir(parents=True, exist_ok=True)
        unfinished = folder / (file.name + ".part")
        try:
            shutil.copyfile(own, unfinished)
            if common.sha256_file(unfinished) != file.sha256:   # it was changed meanwhile
                return None
            unfinished.replace(folder / file.name)
        except OSError as problem:
            log.warn(f"{own} couldn't be copied: {problem}")
            return None
        finally:
            unfinished.unlink(missing_ok=True)
        log.info(f"Using your own download: {own}")
        return folder / file.name

    def source_zip(self, source: PinnedSource, log: Log) -> Optional[Path]:
        """The user's GitHub zip of exactly this commit."""
        others = []
        for path in self._files():
            if path.suffix.lower() == ".zip":
                commit = self._commit_of(path)
                if commit == source.commit:
                    return path
                if commit and path.name.lower().startswith(source.project_name().lower() + "-"):
                    others.append(path)
        for path in others:
            log.warn(f"{path.name} in the input folder is another version of {source.name} than the build needs, so "
                     f"it isn't used. The right one: {source.zip_address()}")
        return None

    def advice(self, addresses: List[str]) -> str:
        """For the message after every place failed."""
        return (f"You can also download it yourself and put it into {self.folder}, then build again:\n  "
                + "\n  ".join(addresses))

    @staticmethod
    def _commit_of(path: Path) -> str:
        """GitHub's zips end with the id of the commit they were made from, as the archive's comment."""
        try:
            with open(path, "rb") as f:
                f.seek(-40, 2)
                end = f.read()
        except OSError:
            return ""
        return end.decode("ascii") if re.fullmatch(rb"[0-9a-f]{40}", end) else ""

    def _say_when_it_is_another_version(self, file: PinnedFile, log: Log) -> None:
        for path in self._files():
            if path.name == file.name:
                log.warn(f"{path} isn't the file the build needs (its content differs), so it isn't used.")

    def _files(self) -> List[Path]:
        from . import inputs   # here, not at the top: it needs the build code, which needs this module
        try:
            return inputs.candidates(self.folder)
        except OSError:
            return []
