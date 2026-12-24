"""One file found in the player's folder, wherever it is kept (on its own, or inside an archive)."""
from __future__ import annotations

import posixpath
import unicodedata
from typing import BinaryIO, Callable, Iterator, Optional


class SourceFile:
    """A file's name and a way to read its bytes. The bytes are read only when they are really needed."""

    COLOUR = "colour"

    def __init__(self, path: str, size: int, read_bytes: Callable[[], bytes],
                 read_head: Optional[Callable[[int], bytes]] = None,
                 on_expected: Optional[Callable[[], None]] = None,
                 pieces: Optional[Callable[[], Iterator[bytes]]] = None,
                 read_part: Optional[Callable[[int, int], bytes]] = None) -> None:
        """read_head: reads only as many of the first bytes as it is told, where that can be done quicker.
        on_expected: see expect(). pieces: see pieces(), where the file need not be held whole.
        read_part: see read_part(), where the file can be read from any place."""
        # A Mac can write "é" as two letters. The same pack has to give the same names on every system.
        path = unicodedata.normalize("NFC", path)
        self.path = path.replace("\\", "/")     # relative to the folder the player picked; "pack.iwd/images/x.iwi"
        self.size = size
        self._read_bytes = read_bytes
        self._read_head = read_head
        self._on_expected = on_expected
        self._pieces = pieces
        self._read_part = read_part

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
        """What kind of file it is, in small letters: by its bytes when they were looked at, else by its name."""
        return self.known_ending or posixpath.splitext(self.name)[1].lower()

    picked = None            # the folder (or file) the player picked that it was found in; its path starts there
    pack = ""                # that folder's name: what the player calls the pack this file is from
    pack_title = ""          # the pack's proper name, when it is a game this tool knows
    archive = None           # the path of the game's archive (.iwd, .pk3) it is in; None: in none
    place = ""               # the folder, in the picked one, of the game it belongs to; "": the picked one itself

    @property
    def game_folder(self) -> str:
        """Where the game's own paths start: "main" for both "main/iw_07.iwd/images/a.iwi" and "main/images/a.iwi"."""
        return posixpath.dirname(self.archive if self.archive is not None else self.folder)

    changed = 0              # when it was written last, in nanoseconds; 0: not known (it isn't a file of its own)
    is_on_its_own = False    # True for a file on the disk, which can be read while others are read too
    known_ending = ""        # set when its bytes say what it is and its name doesn't (see SourceFinder)
    has_quick_head = False   # True where read_head reads no more than it is told; a .rar has to be unpacked for it
    # Gives the file as an open file that reads from where it lies, so it needn't be copied first; None where it
    # can't be had like that (see DiscImageSource).
    open_view: Optional[Callable[[], BinaryIO]] = None

    is_picture = False       # True for a picture that is no file of its own, and so has no ending that says it is one

    # Set by a source that already knows what the picture is for (an .xpak says "diffuseMap"); None: go by the name.
    known_use = None         # COLOUR: a colour map
    known_name = None        # the name shown to the player
    known_identity = None    # what tells it apart from every other picture, wherever its file is
    known_scale = 1.0        # how often its pattern repeats across a gun
    is_a_guns_camo = False   # True when its game's own list says that it is one

    def expect(self) -> None:
        """Tells that this file will be read, after those this was told of before. That makes no difference to most
        files; from a .rar or .7z archive all such files are then unpacked in one go, which is a lot quicker."""
        if self._on_expected:
            self._on_expected()

    def read(self) -> bytes:
        return self._read_bytes()

    def pieces(self) -> Iterator[bytes]:
        """All its bytes, some at a time: for a file that is too large to be held in memory."""
        return self._pieces() if self._pieces else iter((self.read(),))

    def read_part(self, start: int, count: int) -> bytes:
        """So many bytes from the middle of the file; fewer where it ends."""
        if self._read_part:
            return self._read_part(start, count)
        found, at = [], 0
        for piece in self.pieces():
            found.append(piece[max(0, start - at):max(0, start + count - at)])
            at += len(piece)
            if at >= start + count:
                break
        return b"".join(found)

    def read_head(self, count: int) -> bytes:
        """The first bytes, to see what kind of file it is. The newest games have fast files of many gigabytes, and
        reading them whole only to say that they can't be opened would take minutes."""
        return self._read_head(count) if self._read_head else self.read()[:count]

    def read_frames(self, picture_reader):
        """The file as a FrameSequence. A source whose pictures aren't whole files of their own overrides this."""
        return picture_reader.read_frames(self.read())

    def read_small_frames(self, picture_reader, side: int):
        """The same, but only as large as it takes to show it `side` pixels wide, where that is quicker."""
        return self.read_frames(picture_reader)
