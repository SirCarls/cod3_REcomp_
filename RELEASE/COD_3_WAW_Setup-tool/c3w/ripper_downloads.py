"""Getting the rippers other people make (data/dependencies.json lists them) from their makers' own repositories.

Some makers replace the file under one address with every change, so the tested version is gone after a while. The user
is then asked whether the maker's present file may be used instead. It is a question of its own, not one of the
approvals that "--yes" answers, because nobody here has tested that file and there is nothing to compare it with.
"""
from __future__ import annotations

from pathlib import Path
from typing import Callable, Optional

from . import common
from .common import Install, SetupError, human
from .dependency_table import Dependency
from .pinned_download import PinnedDownloader
from .pinned_files import PinnedFile, site_of


class RipperDownload:
    """One ripper's file: the tested version while any place has it (the input folder first), else the maker's present
    one, and that only after the user said yes to exactly that file."""

    def __init__(self, downloader: PinnedDownloader, confirm: Optional[Callable[[str], bool]] = None) -> None:
        self.downloader = downloader
        self.confirm = confirm   # shows a question and gives the answer; without it only the tested version is taken

    def fetch(self, ripper: Dependency, system: str, folder: Path, approval: Install) -> Path:
        """The archive, not unpacked. Raises NotApproved, or SetupError when there is none to be used."""
        tested = ripper.file(system)
        untested = Path(folder) / "untested" / tested.name
        if self._allowed_before(untested):
            return untested
        try:
            return self.downloader.fetch(tested, folder, approval)
        except common.NotApproved:
            raise
        except SetupError as problem:
            if not (ripper.current_release and self.confirm):
                raise
            return self._get_present_file(ripper, tested, untested, approval, problem)

    def _get_present_file(self, ripper: Dependency, tested: PinnedFile, target: Path, approval: Install,
                          problem: SetupError) -> Path:
        """Downloads it, then asks; `problem` is why the tested one couldn't be had. Nothing is opened or started
        before the answer."""
        target.unlink(missing_ok=True)
        common.download(ripper.current_release, target, self.downloader.log, self.downloader.cancel, approval=approval)
        sha256 = common.sha256_file(target)
        if sha256 == tested.sha256:   # the tested file after all: nothing to ask
            return target.replace(target.parent.parent / tested.name)
        if not self.confirm(self._question(ripper, tested, target, sha256, problem)):
            target.unlink()
            raise SetupError(f"{ripper.name}: the tested version couldn't be had, and the maker's present file wasn't "
                             f"allowed.\n{self.downloader.own_downloads.advice(list(tested.addresses))}")
        self._permission(target).write_text(sha256 + "\n", encoding="ascii")
        self.downloader.log.warn(f"{ripper.name}: using the maker's present, untested file (SHA-256 {sha256}).")
        return target

    @staticmethod
    def _question(ripper: Dependency, tested: PinnedFile, path: Path, sha256: str, problem: SetupError) -> str:
        return (f"The {ripper.name} file this tool was tested with (version {ripper.version}, {tested.size_text()}) "
                f"couldn't be had:\n{problem}\n\n{ripper.maker}'s present file, from "
                f"{site_of(ripper.current_release)}:\n\n"
                f"{ripper.current_release}\n{human(path.stat().st_size)}, SHA-256 {sha256}\n\n"
                "It isn't the one we tested, and we can't check it for you. If the tested one only failed because of "
                "your internet connection, say no and try again later. Use this file only if you trust its makers. "
                "Use the present file?")

    @staticmethod
    def _permission(path: Path) -> Path:
        """Where the user's yes is kept: the SHA-256 of the file it was given for."""
        return path.with_name(path.name + ".allowed")

    def _allowed_before(self, path: Path) -> bool:
        permission = self._permission(path)
        return (path.is_file() and permission.is_file()   # as bytes: a damaged note is a no, not a crash
                and permission.read_bytes().strip() == common.sha256_file(path).encode("ascii"))
