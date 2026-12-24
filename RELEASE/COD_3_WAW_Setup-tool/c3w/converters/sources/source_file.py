"""One file found in the player's folder, wherever it is kept (on its own, or inside an archive)."""
from __future__ import annotations

import posixpath
from typing import Callable, Optional


class SourceFile:
    """A file's name and a way to read its bytes. The bytes are read only when they are really needed."""

    COLOUR = "colour"

    def __init__(self, path: str, size: int, read_bytes: Callable[[], bytes],
                 read_head: Optional[Callable[[int], bytes]] = None) -> None:
        """read_head: reads only as many of the first bytes as it is told, where that can be done quicker."""
        self.path = path.replace("\\", "/")     # relative to the folder the player picked; "pack.iwd/images/x.iwi"
        self.size = size
        self._read_bytes = read_bytes
        self._read_head = read_head

    @property
    def folder(self) -> str:
        return posixpath.dirname(self.path)

    @property
    def name(self) -> str:
        return posixpath.basename(self.path)

    @property
    def stem(self) -> str:
        return posixpath.splitext(self.name)[0]

    @property
    def ending(self) -> str:
        return posixpath.splitext(self.name)[1].lower()

    picked = None            # the folder (or file) the player picked that it was found in; its path starts there
    pack = ""                # that folder's name: what the player calls the pack this file is from
    pack_title = ""          # the pack's proper name, when it is a game this tool knows
    archive = None           # the path of the archive it is in; None for a file on its own

    @property
    def game_folder(self) -> str:
        """Where the game's own paths start: "main" for both "main/iw_07.iwd/images/a.iwi" and "main/images/a.iwi"."""
        return posixpath.dirname(self.archive if self.archive is not None else self.folder)

    # Set by a source that already knows what the picture is for (an .xpak says "diffuseMap"); None: go by the name.
    known_use = None         # COLOUR: a colour map
    known_name = None        # the name shown to the player
    known_identity = None    # what tells it apart from every other picture, wherever its file is

    def read(self) -> bytes:
        return self._read_bytes()

    def read_head(self, count: int) -> bytes:
        """The first bytes, to see what kind of file it is. The newest games have fast files of many gigabytes, and
        reading them whole only to say that they can't be opened would take minutes."""
        return self._read_head(count) if self._read_head else self.read()[:count]

    def read_frames(self, picture_reader):
        """The file as a FrameSequence. A source whose pictures aren't whole files of their own overrides this."""
        return picture_reader.read_frames(self.read())
