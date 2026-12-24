"""Dropping files onto the window from the computer's own file manager.

Tk can't take a drop by itself. tkdnd (by George Petasis, under the Tcl/Tk licence) can. The setup tool downloads it
once, after asking, as part of the tkinterdnd2 package (MIT licence; data/dependencies.json), and uses only the tkdnd
folders in it. Without it, or where it doesn't load, everything else works: the page says why dropping is off, and its
Add buttons do the same."""
from __future__ import annotations

import platform
import shutil
import struct
import sys
import threading
import tkinter as tk
import zipfile
from pathlib import Path
from typing import Callable, List, Optional

from .common import Install, Log, SetupError
from .dependency_table import DependencyTable
from .pinned_download import PinnedDownloader


class DropDownload:
    """The downloaded part, in the setup tool's tools folder."""
    PROGRAM = "tkinterdnd2"
    INSIDE = "tkinterdnd2/tkdnd/"          # what is used of the package
    MARKER = ".complete"                   # written last, holds the package's SHA-256

    def __init__(self, tools_folder: Path) -> None:
        self._tools_folder = Path(tools_folder)
        self._release = DependencyTable.of_this_tool().programs[self.PROGRAM]
        self._file = self._release.file("any")
        self.folder = self._tools_folder / f"tkdnd-{self._release.version}"

    def is_there(self) -> bool:
        try:
            return (self.folder / self.MARKER).read_text(encoding="ascii").strip() == self._file.sha256
        except (OSError, UnicodeDecodeError):
            return False

    def about(self) -> str:
        """For the page: how much is downloaded, and from where."""
        return f"{self._release.size_text('any')} from {self._file.sites_text()}"

    def fetch(self, log: Log, cancel: threading.Event) -> None:
        """Asks before it downloads. Raises NotApproved or SetupError."""
        install = Install("tkdnd", self._release.what("any"), str(self.folder), self._release.size_text("any"),
                          self._file.sites_text())
        package = PinnedDownloader(log, cancel).fetch(self._file, self._tools_folder / "downloads", install)
        unfinished = self.folder.with_name(self.folder.name + ".unfinished")
        try:
            shutil.rmtree(unfinished, ignore_errors=True)
            shutil.rmtree(self.folder, ignore_errors=True)
            self._unpack(package, unfinished)
            (unfinished / self.MARKER).write_text(self._file.sha256, encoding="ascii")
            unfinished.rename(self.folder)
        except (OSError, zipfile.BadZipFile) as error:
            raise SetupError(f"The part for dropping files couldn't be unpacked: {error}.") from error

    def library_folder(self, tk_version: str) -> Optional[Path]:
        """The folder with the tkdnd that fits this computer and this Tk; None when there is none for them."""
        system = {"linux": "linux", "win32": "win", "darwin": "osx"}.get(sys.platform)
        machine = platform.machine().lower()
        processor = {"x86_64": "x64", "amd64": "x64", "arm64": "arm64", "aarch64": "arm64", "x86": "x86",
                     "i686": "x86"}.get(machine)
        if system == "win" and struct.calcsize("P") == 4:
            processor = "x86"                  # a 32-bit Python on a 64-bit Windows
        if system is None or processor is None:
            return None
        newer = "-tcl9" if tk_version.startswith("9") else ""
        folder = self.folder / f"{system}-{processor}{newer}"
        return folder if (folder / "pkgIndex.tcl").is_file() else None

    def _unpack(self, package: Path, into: Path) -> None:
        with zipfile.ZipFile(package) as archive:
            for member in archive.namelist():
                parts = member[len(self.INSIDE):].split("/")
                if not member.startswith(self.INSIDE) or member.endswith("/") or ".." in parts or "" in parts:
                    continue
                target = into.joinpath(*parts)
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(archive.read(member))


class FileDrops:
    """Lets widgets of one window take dropped files."""
    KIND = "DND_Files"
    # A drop is always answered with "copy": answered with "move", a file manager deletes what was dropped.
    ANSWER = "copy"

    def __init__(self, root: tk.Misc) -> None:
        self._root = root
        self.is_on = False

    def turn_on(self, download: DropDownload) -> str:
        """"" when widgets can take drops now, else why not, as the end of a sentence."""
        if self.is_on:
            return ""
        folder = download.library_folder(str(self._root.tk.call("info", "patchlevel")))
        if folder is None:
            return "there is no part for it for this kind of computer"
        try:
            self._root.tk.call("lappend", "auto_path", str(folder))
            self._root.tk.call("package", "require", "tkdnd")
        except tk.TclError as error:
            return self._why_not(str(error))
        self.is_on = True
        return ""

    def take(self, widget: tk.Misc, on_files: Callable[[List[Path]], None]) -> None:
        """From now on, files dropped on the widget or on anything in it are given to on_files. Call turn_on first."""
        self._root.tk.call("tkdnd::drop_target", "register", widget._w, self.KIND)
        answer = widget.register(lambda *_: self.ANSWER)
        dropped = widget.register(lambda data: self._dropped(data, on_files))
        for moment in ("DropEnter", "DropPosition"):
            widget.tk.call("bind", widget._w, f"<<{moment}:{self.KIND}>>", answer)
        widget.tk.call("bind", widget._w, f"<<Drop:{self.KIND}>>", f"{dropped} %D")

    def _dropped(self, data: str, on_files: Callable[[List[Path]], None]) -> str:
        paths = [Path(one) for one in self._root.tk.splitlist(data) if one]
        # Answered at once: the file manager waits for the answer, and looking at what was dropped takes a while.
        self._root.after_idle(on_files, paths)
        return self.ANSWER

    @staticmethod
    def _why_not(error: str) -> str:
        """In the player's words. A library that the system lacks is named, so it can be installed."""
        missing = error.split(": cannot open shared object file")[0].rsplit(" ", 1)[-1]
        if "cannot open shared object file" in error and missing.startswith("lib") and "/" not in missing:
            return f"this computer lacks a system library ({missing})"
        return "the part for it doesn't load here"
