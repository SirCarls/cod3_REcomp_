"""Where a ripper's program lies, and how this system starts it."""
from __future__ import annotations

import os
import shutil
from pathlib import Path
from typing import Dict, Iterable, List, Optional


class RipperProgram:
    """A program for this system, or a Windows program that Wine starts."""
    WINES_FOLDER = "wine"
    # Wine works in a folder of its own beside the ripper, not in the player's; it asks for nothing, says nothing of
    # its own among the ripper's lines, and has no screen to open a window on.
    FOR_WINE = {"WINEDEBUG": "-all", "WINEDLLOVERRIDES": "mscoree,mshtml="}
    # A ripper is another maker's program: of this tool's environment it gets only what a program needs to run at all,
    # never the keys and passwords that other programs keep there. (Capitals aside, as Windows has it.)
    PASSED_ON = frozenset((
        "PATH", "HOME", "USER", "LOGNAME", "SHELL", "TERM", "LANG", "LANGUAGE", "LC_ALL", "LC_CTYPE", "LC_MESSAGES",
        "TMPDIR", "TEMP", "TMP", "XDG_RUNTIME_DIR", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME",
        "LD_LIBRARY_PATH", "WINEARCH", "SYSTEMROOT", "SYSTEMDRIVE", "WINDIR", "COMSPEC", "PATHEXT", "USERNAME",
        "USERPROFILE", "HOMEDRIVE", "HOMEPATH", "APPDATA", "LOCALAPPDATA", "PROGRAMDATA", "PROGRAMFILES",
        "PROGRAMFILES(X86)", "COMMONPROGRAMFILES", "ALLUSERSPROFILE", "NUMBER_OF_PROCESSORS",
        "PROCESSOR_ARCHITECTURE"))

    def __init__(self, path: Path, wine: Optional[str] = None) -> None:
        """wine: Wine's own program; None when the ripper is made for this system."""
        self.path = path
        self._wine = wine

    @classmethod
    def find(cls, names: Iterable[str], folders: Iterable[Path]) -> Optional["RipperProgram"]:
        """The first of these programs that lies in one of the folders and can be started here."""
        folders = list(folders)
        wine = cls.wine()
        for name in names:
            needs_wine = name.lower().endswith(".exe") and os.name != "nt"
            if needs_wine and wine is None:
                continue
            for folder in folders:
                if (folder / name).is_file():
                    return cls(folder / name, wine if needs_wine else None)
        return None

    @staticmethod
    def wine() -> Optional[str]:
        """What starts Windows programs on another system; None when there is none."""
        return shutil.which("wine") if os.name != "nt" else None

    def command(self, arguments: Iterable[str]) -> List[str]:
        return ([self._wine] if self._wine else []) + [str(self.path), *arguments]

    @property
    def environment(self) -> Dict[str, str]:
        """The environment variables to start it with."""
        kept = {name: value for name, value in os.environ.items() if name.upper() in self.PASSED_ON}
        if self._wine is None:
            return kept
        return {**kept, **self.FOR_WINE, "WINEPREFIX": str(self.path.resolve().parent / self.WINES_FOLDER)}

    def written_for_it(self, path: Path) -> str:
        """The path as the program understands it: to a Windows program, Wine shows this system's files as drive Z."""
        if self._wine is None:
            return str(path)
        return "Z:" + str(path.resolve()).replace("/", "\\")
