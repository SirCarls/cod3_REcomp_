"""The 7-Zip the setup tool opens a player's archives with."""
from __future__ import annotations

import threading
from pathlib import Path
from typing import Optional

from . import deps
from .common import IS_LINUX, IS_WINDOWS, Log, Runner
from .seven_zip import SevenZip, SevenZipError


class SetupToolSevenZip:
    """This computer's own 7-Zip when it opens every kind of archive. (Many Linux systems have one that can't unpack a
    .rar.) Else the official one, which is downloaded into the setup tool's tools folder the first time; the player is
    asked before that."""

    def __init__(self, tools_folder: Path, runner: Runner, log: Log, cancel: threading.Event) -> None:
        self._about_downloads = (tools_folder, runner, log, cancel)

    def get(self) -> Optional[SevenZip]:
        """None when there is none, and none for this system to download."""
        own = SevenZip.installed()
        if own is not None and self._opens_everything(own):
            return own
        if IS_WINDOWS:
            return SevenZip(deps.fetch_windows_fallback("7zip-win", *self._about_downloads) / "7z.exe")
        if IS_LINUX:
            return SevenZip(deps.fetch_portable("7zip-linux", *self._about_downloads) / "7zz")
        return own

    @staticmethod
    def _opens_everything(own: SevenZip) -> bool:
        try:
            return own.unpacks_rar
        except SevenZipError:               # it doesn't start: a broken link, or a guard against viruses holds it
            return False
